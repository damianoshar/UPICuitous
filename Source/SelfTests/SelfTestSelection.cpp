#include <JuceHeader.h>
#include "../MainComponent.h"
#include "SelfTest.h"
#include "SelfTestAccess.h"

//==============================================================================
// R3.3: the selection model - what is selected.
//
// The selection is the shell's answer to "what is the user working on?": the
// selected wave, envelope, amplitude table, sequence, group, channel and
// sample slot, and the arc the canvas points at. R3.3 moves it behind the
// document session (the review's R006), and this suite is its contract.
//
// The suite reads the selection through the component's own doors (the
// selected*ForTest accessors), so the move does not change the checks.
//
// The components are made in plugin mode: the selection does not depend on
// the window, and the plugin mode does not open an audio device.

namespace
{
    // A piece with two wavetables, two envelopes, two amplitude tables, one
    // performance sequence and two mixer channels.
    upic::PieceModel makeBankPiece()
    {
        upic::PieceModel m;

        upic::Waveform w0 (10, "Wave 10", upic::paletteColour (0));
        w0.makeSine();
        m.waveforms.push_back (w0);

        upic::Waveform w1 (11, "Wave 11", upic::paletteColour (1));
        w1.makeSine();
        m.waveforms.push_back (w1);

        upic::Envelope e0 (20, "Env 20", upic::paletteColour (1));
        e0.presetFlat();
        m.envelopes.push_back (e0);

        upic::Envelope e1 (21, "Env 21", upic::paletteColour (2));
        e1.presetFlat();
        m.envelopes.push_back (e1);

        // WP2: the amplitude conversion tables
        m.amplitudeTables.push_back (
            upic::makeAmplitudeTable (5, "S", juce::Colour (0xff5aa0c8), upic::ampS));
        m.amplitudeTables.push_back (
            upic::makeAmplitudeTable (6, "T", juce::Colour (0xffa0c85a), upic::ampS));

        // WP4: the performance sequence
        upic::PerformanceSequence seq;
        seq.id = 3;
        seq.name = "Seq 3";
        seq.points = { { 0.0, 0, 0.0 }, { 4.0, 1, 1.5 } };
        m.sequences.push_back (seq);

        // WP6: the mixer channels
        upic::Channel c0;
        c0.id = 1;
        c0.name = "Bus";
        c0.colour = juce::Colour (0xff5ac8fa);
        c0.gain = 0.9f;
        m.channels.push_back (c0);

        upic::Channel c1;
        c1.id = 2;
        c1.name = "Bus 2";
        c1.colour = juce::Colour (0xffc8fa5a);
        c1.gain = 0.8f;
        m.channels.push_back (c1);
        m.nextChannelId = 3;

        m.pages.push_back (upic::Page());
        return m;
    }
}

void upic::runSelectionChecks (SelfTest& t)
{
    auto check = [&t] (bool ok, const juce::String& name, const juce::String& detail = {})
    {
        t.check (ok, name, detail);
    };

    // --- a fresh document ----------------------------------------------------
    {
        auto mcHolder = std::make_unique<MainComponent> (true);
        auto& mc = *mcHolder;
        check (SelfTestAccess::document (mc).selection().wave == 0,
               "a fresh document selects the first wavetable",
               juce::String (SelfTestAccess::document (mc).selection().wave));
        check (SelfTestAccess::document (mc).selection().envelope == 0,
               "a fresh document selects the first envelope",
               juce::String (SelfTestAccess::document (mc).selection().envelope));
        check (SelfTestAccess::document (mc).selection().sampleSlot == 0,
               "a fresh document selects the first sample slot",
               juce::String (SelfTestAccess::document (mc).selection().sampleSlot));
        check (SelfTestAccess::document (mc).selection().ampTable == -1,
               "a fresh document selects no amplitude table",
               juce::String (SelfTestAccess::document (mc).selection().ampTable));
        check (SelfTestAccess::document (mc).selection().sequence == -1,
               "a fresh document selects no performance sequence",
               juce::String (SelfTestAccess::document (mc).selection().sequence));
        check (SelfTestAccess::document (mc).selection().group == -1,
               "a fresh document selects no group",
               juce::String (SelfTestAccess::document (mc).selection().group));
        check (SelfTestAccess::document (mc).selection().channel == -1,
               "a fresh document selects no mixer channel",
               juce::String (SelfTestAccess::document (mc).selection().channel));
        check (SelfTestAccess::document (mc).selection().arc == -1,
               "a fresh document selects no arc",
               juce::String (SelfTestAccess::document (mc).selection().arc));
        check ((int) SelfTestAccess::document (mc).selection().arcSelection.size() == 0,
               "a fresh document has no arc selection",
               juce::String ((int) SelfTestAccess::document (mc).selection().arcSelection.size()));
    }

    // --- a load --------------------------------------------------------------
    {
        auto mcHolder = std::make_unique<MainComponent> (true);
        auto& mc = *mcHolder;
        // the selection is on the second wavetable of the fresh bank when
        // the piece is loaded
        SelfTestAccess::selectWaveform (mc, 1);
        check (SelfTestAccess::document (mc).selection().wave == 1,
               "the wavetable can be selected before the load",
               juce::String (SelfTestAccess::document (mc).selection().wave));

        check (mc.loadFromVar (upic::pieceToVar (makeBankPiece())),
               "the bank piece loads");

        check (SelfTestAccess::document (mc).selection().wave == 10,
               "the load selects the first wavetable of the piece it loads",
               juce::String (SelfTestAccess::document (mc).selection().wave));
        check (SelfTestAccess::document (mc).selection().envelope == 20,
               "the load selects the first envelope of the piece it loads",
               juce::String (SelfTestAccess::document (mc).selection().envelope));
        check (SelfTestAccess::document (mc).selection().sampleSlot == 0,
               "the load selects the first sample slot",
               juce::String (SelfTestAccess::document (mc).selection().sampleSlot));
        check (SelfTestAccess::document (mc).selection().channel == 1,
               "the load selects the first mixer channel",
               juce::String (SelfTestAccess::document (mc).selection().channel));
        check (SelfTestAccess::document (mc).selection().sequence == 3,
               "the load selects the first performance sequence",
               juce::String (SelfTestAccess::document (mc).selection().sequence));
        check (SelfTestAccess::document (mc).selection().ampTable == -1,
               "the load leaves the amplitude table selection alone",
               juce::String (SelfTestAccess::document (mc).selection().ampTable));
        check (SelfTestAccess::document (mc).selection().group == -1,
               "the load leaves the group selection alone",
               juce::String (SelfTestAccess::document (mc).selection().group));
    }

    // --- deleting the selected item -------------------------------------------
    {
        auto mcHolder = std::make_unique<MainComponent> (true);
        auto& mc = *mcHolder;
        mc.loadFromVar (upic::pieceToVar (makeBankPiece()));
        SelfTestAccess::selectWaveform (mc, 10);
        check (SelfTestAccess::document (mc).selection().wave == 10,
               "the wavetable is selected before the delete",
               juce::String (SelfTestAccess::document (mc).selection().wave));

        // the delete acts on the selected wavetable and the replacement
        // takes its place in the selection
        check (mc.libraryDeleteWave (11),
               "the selected wavetable is deleted");
        check (SelfTestAccess::document (mc).selection().wave == 11,
               "the delete selects the replacement",
               juce::String (SelfTestAccess::document (mc).selection().wave));
    }
    {
        auto mcHolder = std::make_unique<MainComponent> (true);
        auto& mc = *mcHolder;
        mc.loadFromVar (upic::pieceToVar (makeBankPiece()));
        SelfTestAccess::selectEnvelope (mc, 20);
        check (SelfTestAccess::document (mc).selection().envelope == 20,
               "the envelope is selected before the delete",
               juce::String (SelfTestAccess::document (mc).selection().envelope));

        check (mc.libraryDeleteEnvelope (21),
               "the selected envelope is deleted");
        check (SelfTestAccess::document (mc).selection().envelope == 21,
               "the delete selects the replacement",
               juce::String (SelfTestAccess::document (mc).selection().envelope));
    }

    // --- two documents ----------------------------------------------------------
    {
        auto firstHolder = std::make_unique<MainComponent> (true);
        auto& first = *firstHolder;
        auto secondHolder = std::make_unique<MainComponent> (true);
        auto& second = *secondHolder;

        first.loadFromVar (upic::pieceToVar (makeBankPiece()));
        second.loadFromVar (upic::pieceToVar (makeBankPiece()));

        SelfTestAccess::selectWaveform (first, 11);
        SelfTestAccess::selectEnvelope (first, 21);
        check (SelfTestAccess::document (first).selection().wave == 11
               && SelfTestAccess::document (first).selection().envelope == 21,
               "the first document selects its own items",
               juce::String (SelfTestAccess::document (first).selection().wave) + "/"
               + juce::String (SelfTestAccess::document (first).selection().envelope));
        check (SelfTestAccess::document (second).selection().wave == 10
               && SelfTestAccess::document (second).selection().envelope == 20,
               "the second document keeps its own selection",
               juce::String (SelfTestAccess::document (second).selection().wave) + "/"
               + juce::String (SelfTestAccess::document (second).selection().envelope));
    }

    // --- the canvas selection ----------------------------------------------------
    {
        auto mcHolder = std::make_unique<MainComponent> (true);
        auto& mc = *mcHolder;
        mc.loadFromVar (upic::pieceToVar (makeBankPiece()));
        check (SelfTestAccess::document (mc).selection().arc == -1,
               "the load leaves no arc selected",
               juce::String (SelfTestAccess::document (mc).selection().arc));
    }
}
