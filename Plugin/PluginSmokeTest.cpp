// Smoke test for the VST3 wrapper (v1.11): builds the real
// UpicuitousAudioProcessor and drives it the way a host would - constructs it
// without an audio device, prepares, feeds the input bus, renders through
// processBlock, and round-trips the host state. No DAW required.
//
//   cmake --build Builds/Plugin --config Release --target UPICuitousPluginSmokeTest
//   Builds\Plugin\UPICuitousPluginSmokeTest_artefacts\Release\UPICuitousPluginSmokeTest.exe
#include "../Source/SelfTests/HostTestAccess.h"
#include <JuceHeader.h>
#include <thread>
#include "PluginProcessor.h"
#include "MainComponent.h"
#include "ApplicationAudio.h"
#include "../Source/SelfTests/SelfTestAccess.h"

namespace upic
{
    struct PluginSessionTestAccess
    {
        static void play (PluginSession& session)
        {
            session.audio_->transportMachine.play ([] (TransportOutcome) {});
        }
    };
}

namespace
{
int failures = 0;

void check(bool ok, const juce::String& what, const juce::String& detail = {})
{
    if (! ok) ++failures;
    std::cout << (ok ? "PASS  " : "FAIL  ") << what
              << (detail.isEmpty() ? juce::String() : "  [" + detail + "]") << std::endl;
}

juce::Component* findIn(juce::Component& c, const juce::String& n)
{
    if (c.getName() == n) return &c;
    for (int i = 0; i < c.getNumChildComponents(); ++i)
        if (auto* r = findIn(*c.getChildComponent(i), n))
            return r;
    return nullptr;
}
} // namespace

int main()
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    std::cout << "UPICuitous VST3 smoke test" << std::endl;

    {
        UpicuitousAudioProcessor proc;
        auto& main = static_cast<MainComponent&> (proc.editorContent());
        check (&proc.editorContent() == &main,
              "repeated editor requests reuse one presentation");
        check(main.isPluginMode(), "MainComponent runs in plugin mode (no device)");

        const double sr = 44100.0;
        const int blockSize = 512;

        // R7.1: a deterministic one-page piece for the lifetime checks, and
        // a helper that renders a number of host blocks and reports the peak.
        const juce::String renderPiece =
            "{\"master\":1,\"pages\":[{\"duration\":4,\"nextArcId\":2,\"arcs\":["
            "{\"id\":1,\"mode\":0,\"waveformId\":1,\"envelopeId\":0,\"intensity\":0.8,"
            "\"points\":[{\"t\":0,\"f\":220},{\"t\":4,\"f\":440}]}]}]}";
        auto renderPeak = [] (UpicuitousAudioProcessor& p, int blocks, int blockSamples)
        {
            juce::MidiBuffer m;
            juce::AudioBuffer<float> b (2, blockSamples);
            float pk = 0.0f;
            for (int i = 0; i < blocks; ++i)
            {
                b.clear();
                p.processBlock (b, m);
                pk = juce::jmax (pk, b.getMagnitude (0, 0, blockSamples),
                                 b.getMagnitude (1, 0, blockSamples));
            }
            return pk;
        };

        {
            UpicuitousAudioProcessor headless;
            auto& session = headless.getSession();
            headless.setStateInformation (renderPiece.toRawUTF8(), (int) renderPiece.getNumBytesAsUTF8());
            headless.prepareToPlay (sr, blockSize);
            juce::MemoryBlock before;
            headless.getStateInformation (before);
            headless.setStateInformation ("{}", 2);
            juce::MemoryBlock after;
            headless.getStateInformation (after);
            check (before == after && before.getSize() > 0, "invalid state preserves the headless piece");
            upic::PluginSessionTestAccess::play (session);
            check (renderPeak (headless, 32, blockSize) > 0.001f, "headless playback renders the restored piece");
            check (! session.hasPresentation(), "host lifecycle and state need no editor");
            auto& opened = static_cast<MainComponent&> (headless.editorContent());
            check (session.hasPresentation() && upic::exactlyEqual (HostTestAccess::page (opened).durationSec, 4.0)
                   && HostTestAccess::page (opened).arcs.size() == 1, "first editor inherits the host piece");
            check (renderPeak (headless, 8, blockSize) > 0.001f, "opening the first editor preserves playback");
            headless.releaseResources();
        }

        proc.prepareToPlay(sr, blockSize);
        check(proc.getTotalNumInputChannels() == 2 && proc.getTotalNumOutputChannels() == 2,
              "stereo in / stereo out layout");

        // the JUCE process buffer is in-place: channel k carries input k on
        // entry, then the output - 2 channels for a 2 in / 2 out plugin
        juce::AudioBuffer<float> buf(2, blockSize);
        juce::MidiBuffer midi;
        check(proc.getBusBuffer(buf, false, 0).getWritePointer(0) == buf.getWritePointer(0),
              "host buffer is in-place (output bus starts at channel 0)");

        // The transport uses captions and the monitor has a stable control name.
        auto* playBtn = dynamic_cast<juce::Button*>(findIn(main, "Play"));
        auto* stopBtn = dynamic_cast<juce::Button*>(findIn(main, "Stop"));
        auto* monBtn  = dynamic_cast<juce::Button*>(findIn(main, "monBtn"));
        check(playBtn != nullptr && stopBtn != nullptr && monBtn != nullptr,
              "transport + monitor controls found in the UI");

        // 1) stopped -> silence
        buf.clear();
        proc.processBlock(buf, midi);
        check(buf.getMagnitude(0, 0, blockSize) == 0.0f
                  && buf.getMagnitude(1, 0, blockSize) == 0.0f,
              "silent output while stopped");

        // 2) the host input bus reaches the monitor mix (Live tab plumbing)
        if (monBtn != nullptr)
        {
            monBtn->setToggleState(true, juce::dontSendNotification);
            monBtn->onClick(); // plugin mode: the host bus is the live input
            for (int i = 0; i < blockSize; ++i)
            {
                const float s = 0.5f * std::sin(juce::MathConstants<float>::twoPi
                                                * 220.0f * (float) i / (float) sr);
                buf.setSample(0, i, s);
                buf.setSample(1, i, s);
            }
            proc.processBlock(buf, midi);
            // input gain defaults to 0.8 -> about 0.4 peak for a 0.5 sine
            check(buf.getMagnitude(0, 0, blockSize) > 0.25f,
                  "host input reaches the monitor mix",
                  juce::String(buf.getMagnitude(0, 0, blockSize)));
            monBtn->setToggleState(false, juce::dontSendNotification);
            monBtn->onClick();
        }

        // 3) Play renders the piece through processBlock (internal transport)
        if (playBtn != nullptr && stopBtn != nullptr)
        {
            playBtn->onClick();
            float pk = 0.0f;
            for (int b = 0; b < 200; ++b) // ~2.3 s of host blocks
            {
                buf.clear();
                proc.processBlock(buf, midi);
                pk = juce::jmax(pk, buf.getMagnitude(0, 0, blockSize),
                                buf.getMagnitude(1, 0, blockSize));
            }
            check(pk > 0.1f, "Play renders audio through processBlock", juce::String(pk));
            stopBtn->onClick();
        }

        // 4) host state: the same JSON text as a saved .upic.json piece
        juce::MemoryBlock mb;
        proc.getStateInformation(mb);
        const auto text = mb.toString();
        check(text.contains("UPICuitous") && text.contains("pages"),
              "host state is a .upic.json piece", juce::String((int) mb.getSize()) + " bytes");
        {
            UpicuitousAudioProcessor other;
            other.prepareToPlay(sr, blockSize);
            check (other.getActiveEditor() == nullptr,
                  "a state load needs no editor");
            other.setStateInformation(mb.getData(), (int) mb.getSize());
            juce::MemoryBlock mb2;
            other.getStateInformation(mb2);
            const auto restored = mb2.toString();
            if (restored != text)
            {
                int i = 0;
                auto a = text.getCharPointer(), b = restored.getCharPointer();
                while (! a.isEmpty() && a.getAndAdvance() == b.getAndAdvance()) ++i;
                std::cout << "First state difference at " << i << " "
                          << text.substring (i - 40, i + 65) << " -> "
                          << restored.substring (i - 40, i + 65) << std::endl;
            }
            check(restored == text, "state round-trips through host save/load");
        }

        // v1.33.4 (M23): the exports use the host's rate - in a plugin there
        // is no audio device, so the export used to fall back to 44.1 kHz and
        // sound different from the session.
        check(upic::exactlyEqual (main.exportSampleRate(), sr),
              "the export uses the host's sample rate",
              juce::String(main.exportSampleRate(), 0) + " Hz (host " + juce::String(sr, 0) + " Hz)");

        // 6) the host latency: a live-only page reports the shifter's delay
        //    (the component publishes it from its status timer, so the
        //     message loop has to run for it to reach the host)
        {
            const juce::String json = "{\"pages\":[{\"duration\":4,\"nextArcId\":9,\"arcs\":["
                                     "{\"id\":2,\"mode\":2,\"points\":[{\"t\":0,\"f\":220},{\"t\":2,\"f\":220}]}]}]}";
            main.loadFromVar(juce::JSON::parse(json));
            const int want = (int) std::ceil(upic::GrainShifter::kLagSec * (float) sr);
            // Some hosts restore and prepare on a worker before constructing
            // an editor. The latency must be ready without pumping UI events.
            {
                UpicuitousAudioProcessor workerHost;
                std::thread worker ([&]
                {
                    workerHost.setStateInformation (json.toRawUTF8(), (int) json.getNumBytesAsUTF8());
                    workerHost.prepareToPlay (48000.0, blockSize);
                });
                worker.join();
                check (! workerHost.getSession().hasPresentation()
                       && workerHost.getLatencySamples() == (int) std::ceil (upic::GrainShifter::kLagSec * 48000.0),
                       "headless worker restore and prepare publish latency at 48 kHz");
                workerHost.prepareToPlay (sr, blockSize);
                check (workerHost.getLatencySamples() == want, "headless reprepare updates latency");
                workerHost.setStateInformation (renderPiece.toRawUTF8(), (int) renderPiece.getNumBytesAsUTF8());
                check (workerHost.getLatencySamples() == 0, "a headless oscillator page clears live latency");
                workerHost.releaseResources();
                check (! workerHost.getSession().hasPresentation(), "worker lifecycle never creates a desktop view");
            }
            check(main.liveLatencySamples() == want, "the component computes the live latency",
                  juce::String(main.liveLatencySamples()) + " samples (want " + juce::String(want) + ")");
            // the status timer publishes it in a real host; a console app has
            // no message loop (modal loops are compiled out for plugins), so
            // the publication is triggered directly here
            main.publishLatency();
            check(proc.getLatencySamples() == want,
                  "host latency reported for a live-only page",
                  juce::String(proc.getLatencySamples()) + " samples (want "
                      + juce::String(want) + ")");
        }

        // 7) R7.1: the editor hosts the processor UI, detaches cleanly, and
        //    the processor keeps rendering with no editor open. The piece is
        //    reloaded because section 6 left a live-only page behind.
        {
            check (proc.getActiveEditor() == nullptr,
                   "a processor starts with no editor");

            main.loadFromVar (juce::JSON::parse (renderPiece));
            SelfTestAccess::startPlayback (main);

            juce::MemoryBlock beforeEditor;
            proc.getStateInformation (beforeEditor);

            std::unique_ptr<juce::AudioProcessorEditor> ed(proc.createEditor());
            check(ed != nullptr && ed->getWidth() == 1280 && ed->getHeight() == 800,
                  "editor opens at 1280x800");
            check(main.getParentComponent() == ed.get(), "editor hosts the processor UI");
            bool hostsSession = false;
            for (int i = 0; i < ed->getNumChildComponents(); ++i)
                if (ed->getChildComponent(i) == &main)
                    hostsSession = true;
            check(hostsSession,
                  "the editor attaches the session's component");
            check(renderPeak (proc, 32, blockSize) > 0.05f,
                  "audio renders with the editor open");

            ed.reset(); // the host closes the window / destroys the editor
            check(main.getParentComponent() == nullptr, "UI survives closing the editor");
            check(renderPeak (proc, 32, blockSize) > 0.05f,
                  "audio keeps rendering after the editor is gone");

            std::unique_ptr<juce::AudioProcessorEditor> ed2(proc.createEditor());
            check(ed2 != nullptr && main.getParentComponent() == ed2.get(),
                  "a second editor reattaches the same session");
            ed2.reset();

            SelfTestAccess::stopPlayback (main);
            juce::MemoryBlock afterEditor;
            proc.getStateInformation (afterEditor);
            check(afterEditor.toString() == beforeEditor.toString(),
                  "opening and closing the editor does not change the piece");
        }

        // 8) v1.33.4 (H10): a state load that arrives after the processor is
        //    gone must not touch the dead component. The marshalled load
        //    (the one a host triggers from a foreign thread) carries a
        //    handle that is nulled when the component dies - the old code
        //    captured a raw pointer and dereferenced freed memory.
        {
            juce::Component::SafePointer<MainComponent> safe (nullptr);
            {
                UpicuitousAudioProcessor tmp;
                tmp.prepareToPlay (sr, blockSize);
                safe = &static_cast<MainComponent&> (tmp.editorContent());
                check (safe != nullptr, "the state handle follows the component");
            }
            check (safe == nullptr, "the state handle is cleared when the component dies");
            upic::PluginSession::applyState (safe, juce::JSON::parse ("{\"pages\":[]}"));
            check (true, "a state load after the processor's death is skipped, not a crash");
        }

        // 9) v1.33.4 (M18): the host's MIDI reaches the app. The VST3 only
        //    declares a MIDI input bus when the build asked for one
        //    (NEEDS_MIDI_INPUT in Plugin/CMakeLists.txt - the compile-time
        //    guard in PluginProcessor.cpp keeps the two in step); here the
        //    message itself is checked.
        {
            check (proc.acceptsMidi(), "the processor accepts MIDI");
            juce::MidiBuffer hostMidi;
            hostMidi.addEvent (juce::MidiMessage::controllerEvent (3, 42, 99), 0);
            proc.processBlock (buf, hostMidi);
            const auto activity = main.midiHub().pollActivity();
            // v1.33.4 (M20): the app uses the channel INDEX (0..15) - the
            // host's MIDI channel 3 is the app's channel 2.
            check (activity.valid && activity.type == MidiHub::kTypeCc
                   && activity.channel == 2 && activity.number == 42 && activity.value == 99,
                   "the host's MIDI reaches the app",
                   "ch " + juce::String (activity.channel + 1) + " CC "
                       + juce::String (activity.number) + " = " + juce::String (activity.value));
        }
        // 10) v1.33.4 (M24): the host's RIGHT input channel reaches the app
        //     even when the host's output is mono. The old code passed only
        //     the output bus's view to the component, so in a stereo-in /
        //     mono-out layout the right input channel was never seen by the
        //     input tap (the live arcs and the capture heard the left
        //     channel only).
        {
            UpicuitousAudioProcessor proc2;
            juce::AudioProcessor::BusesLayout layout;
            layout.inputBuses.add (juce::AudioChannelSet::stereo());
            layout.outputBuses.add (juce::AudioChannelSet::mono());
            proc2.setBusesLayout (layout);
            proc2.prepareToPlay (sr, blockSize);
            auto& main2 = static_cast<MainComponent&> (proc2.editorContent());

            juce::AudioBuffer<float> buf2 (2, blockSize);
            buf2.clear();
            for (int i = 0; i < blockSize; ++i)
                buf2.setSample (1, i, 0.5f); // only the RIGHT channel carries signal
            juce::MidiBuffer midi2;
            proc2.processBlock (buf2, midi2);
            check (SelfTestAccess::inputTapPeak (main2, 1) > 0.4f
                   && SelfTestAccess::inputTapPeak (main2, 0) < 0.01f,
                   "the host's right input channel reaches the app (stereo in, mono out)",
                   "L " + juce::String (SelfTestAccess::inputTapPeak (main2, 0), 4)
                     + " R " + juce::String (SelfTestAccess::inputTapPeak (main2, 1), 4));
        }

        // M74: the host negotiates four outputs, then plays four simultaneous
        // pitched arcs assigned to non-consecutive mixer channel IDs.
        {
            UpicuitousAudioProcessor p;
            juce::AudioProcessor::BusesLayout layout;
            layout.inputBuses.add (juce::AudioChannelSet::stereo());
            layout.outputBuses.add (juce::AudioChannelSet::quadraphonic());
            const bool quadAccepted = p.setBusesLayout (layout);
            check (quadAccepted && p.getTotalNumOutputChannels() == 4,
                   "the host can negotiate four plugin outputs");

            layout.outputBuses.set (0, juce::AudioChannelSet::create9point1point6());
            check (p.checkBusesLayoutSupported (layout), "16 output channels are supported");
            layout.outputBuses.set (0, juce::AudioChannelSet::discreteChannels (17));
            check (! p.checkBusesLayoutSupported (layout), "output layouts above 16 are refused");

            if (quadAccepted)
            {
                const std::array<int, 4> bins { 4, 7, 11, 17 };
                const std::array<int, 4> channelIds { 9, 2, 14, 6 };
                juce::String channelJson;
                juce::String arcJson;
                for (int c = 0; c < 4; ++c)
                {
                    if (c != 0)
                    {
                        channelJson << ",";
                        arcJson << ",";
                    }
                    const auto channelId = channelIds[(size_t) c];
                    const auto pitch = sr * (double) bins[(size_t) c] / (double) blockSize;
                    channelJson << "{\"id\":" << channelId << ",\"name\":\"Bus " << c + 1 << "\"}";
                    arcJson << "{\"id\":" << c + 1 << ",\"mode\":0,\"waveformId\":1,"
                            << "\"envelopeId\":0,\"intensity\":0.6,\"ch\":" << channelId
                            << ",\"points\":[{\"t\":0,\"f\":" << pitch
                            << "},{\"t\":4,\"f\":" << pitch << "}]}";
                }
                const juce::String piece = "{\"master\":1,\"channels\":[" + channelJson
                    + "],\"pages\":[{\"duration\":4,\"nextArcId\":5,\"arcs\":[" + arcJson + "]}]}";
                auto& m = static_cast<MainComponent&> (p.editorContent());
                p.prepareToPlay (sr, blockSize);
                m.loadFromVar (juce::JSON::parse (piece));
                SelfTestAccess::startPlayback (m);
                juce::MidiBuffer mixerMidi;
                juce::AudioBuffer<float> buffer (4, blockSize);
                for (int block = 0; block < 12; ++block)
                {
                    buffer.clear();
                    p.processBlock (buffer, mixerMidi);
                }
                for (int output = 0; output < 4; ++output)
                {
                    const float* samples = buffer.getReadPointer (output);
                    for (int input = 0; input < 4; ++input)
                    {
                        double sine = 0.0, cosine = 0.0;
                        for (int i = 0; i < blockSize; ++i)
                        {
                            const double phase = juce::MathConstants<double>::twoPi
                                * (double) bins[(size_t) input] * (double) i / (double) blockSize;
                            sine += samples[i] * std::sin (phase);
                            cosine += samples[i] * std::cos (phase);
                        }
                        const double amplitude = 2.0 * std::hypot (sine, cosine) / (double) blockSize;
                        check (output == input ? amplitude > 0.03 : amplitude < 0.005,
                               "output " + juce::String (output + 1) + " / mixer channel "
                                   + juce::String (channelIds[(size_t) input]),
                               juce::String (amplitude, 5));
                    }
                }
                SelfTestAccess::stopPlayback (m);
            }
        }

        // 11) R7.1: repeated preparation and release with no editor. A
        //     released processor is silent; a re-prepared one renders again.
        {
            UpicuitousAudioProcessor p;
            auto& m = static_cast<MainComponent&> (p.editorContent());
            check (p.getActiveEditor() == nullptr,
                   "a second processor also starts with no editor");
            p.prepareToPlay (sr, blockSize);
            m.loadFromVar (juce::JSON::parse (renderPiece));
            SelfTestAccess::startPlayback (m);
            check (renderPeak (p, 3, blockSize) > 0.01f,
                   "a processor renders with no editor");
            p.releaseResources();
            check (renderPeak (p, 3, blockSize) == 0.0f,
                   "a released processor is silent with no editor");
            p.prepareToPlay (sr, blockSize);
            check (renderPeak (p, 3, blockSize) > 0.01f,
                   "a re-prepared processor renders again");
            SelfTestAccess::stopPlayback (m);
        }

        // 12) R7.1: the host's rate and block size change with no editor.
        {
            UpicuitousAudioProcessor p;
            auto& m = static_cast<MainComponent&> (p.editorContent());
            m.loadFromVar (juce::JSON::parse (renderPiece));
            p.prepareToPlay (48000.0, 1024);
            check (m.exportSampleRate() == 48000.0,
                   "a 48 kHz preparation publishes its rate",
                   juce::String (m.exportSampleRate(), 0));
            SelfTestAccess::startPlayback (m);
            check (renderPeak (p, 3, 1024) > 0.01f,
                   "a 1024-sample host block renders");
            p.prepareToPlay (96000.0, 256);
            check (m.exportSampleRate() == 96000.0,
                   "a 96 kHz preparation publishes its rate",
                   juce::String (m.exportSampleRate(), 0));
            check (renderPeak (p, 3, 256) > 0.01f,
                   "a 256-sample host block renders");
            SelfTestAccess::stopPlayback (m);
        }

        // 13) R7.1: two processors own two independent sessions.
        {
            const juce::String pieceA =
                "{\"master\":1,\"pages\":[{\"duration\":4,\"nextArcId\":2,\"arcs\":["
                "{\"id\":1,\"mode\":0,\"waveformId\":1,\"envelopeId\":0,\"intensity\":0.8,"
                "\"points\":[{\"t\":0,\"f\":220},{\"t\":4,\"f\":440}]}]}]}";
            const juce::String pieceB =
                "{\"master\":1,\"pages\":[{\"duration\":4,\"nextArcId\":2,\"arcs\":["
                "{\"id\":1,\"mode\":0,\"waveformId\":1,\"envelopeId\":0,\"intensity\":0.8,"
                "\"points\":[{\"t\":0,\"f\":330},{\"t\":4,\"f\":550}]}]}]}";
            UpicuitousAudioProcessor p1, p2;
            static_cast<MainComponent&> (p1.editorContent()).loadFromVar (juce::JSON::parse (pieceA));
            static_cast<MainComponent&> (p2.editorContent()).loadFromVar (juce::JSON::parse (pieceB));
            juce::MemoryBlock s1, s2;
            p1.getStateInformation (s1);
            p2.getStateInformation (s2);
            check (s1.toString() != s2.toString(),
                   "two processors keep separate pieces");
            p1.prepareToPlay (sr, blockSize);
            p2.prepareToPlay (sr, blockSize);
            SelfTestAccess::startPlayback (static_cast<MainComponent&> (p1.editorContent()));
            SelfTestAccess::startPlayback (static_cast<MainComponent&> (p2.editorContent()));
            check (renderPeak (p1, 3, blockSize) > 0.01f
                   && renderPeak (p2, 3, blockSize) > 0.01f,
                   "both processors render their own piece");
            SelfTestAccess::stopPlayback (static_cast<MainComponent&> (p1.editorContent()));
            SelfTestAccess::stopPlayback (static_cast<MainComponent&> (p2.editorContent()));
        }
    }

    std::cout << (failures == 0 ? "ALL CHECKS PASSED"
                                : "FAILURES: " + std::to_string(failures)) << std::endl;
    return failures == 0 ? 0 : 1;
}
