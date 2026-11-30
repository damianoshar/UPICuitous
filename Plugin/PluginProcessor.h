#pragma once
#include <JuceHeader.h>

#include "PluginSession.h"

//==============================================================================
// VST3 wrapper (v1.11). The whole app UI + engine lives in the session's
// component, constructed in plugin mode: it never opens an audio device, the
// host's processBlock drives prepareToPlay / getNextAudioBlock, and the
// Live-tab input tap reads the host's input bus instead of the device callback
// buffer. Piece state is the same JSON text as a saved .upic.json file.
//
// R7.1 (the review's R075): the processor owns a PluginSession, not the
// desktop shell. The host-facing wrapper and the editor no longer include
// MainComponent; the session's implementation is the one place that does.
//==============================================================================
class UpicuitousAudioProcessor : public juce::AudioProcessor
{
public:
    UpicuitousAudioProcessor();
    ~UpicuitousAudioProcessor() override;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "UPICuitous"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}

    // v1.16: the host's delay compensation. JUCE notifies the host itself
    // when setLatencySamples() changes the value, so the component only has
    // to tell us what the current page needs.
    void setHostLatency(int samples) { setLatencySamples(juce::jmax(0, samples)); }

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    // R7.1: the processor's session. The editor attaches the component it
    // exposes; the processor's host-facing code no longer names the shell.
    upic::PluginSession& getSession() noexcept { return *session; }
    const upic::PluginSession& getSession() const noexcept { return *session; }

private:
    // Declared before the session so it outlives the session's latency
    // callback: the component may publish its latency while it is being torn
    // down, and the callback reads this flag.
    std::atomic<bool> alive { true };
    std::unique_ptr<upic::PluginSession> session;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(UpicuitousAudioProcessor)
};
