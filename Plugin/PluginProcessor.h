#pragma once
#include <JuceHeader.h>

#include "PluginSession.h"

// Host processing starts without an editor. The first editor creates a
// reusable presentation that stays attached across window closures.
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

    juce::Component& editorContent();
    upic::PluginSession& getSession() noexcept { return *session; }
    const upic::PluginSession& getSession() const noexcept { return *session; }

private:
    // Declared before the session so it outlives the session's latency
    // callback: the component may publish its latency while it is being torn
    // down, and the callback reads this flag.
    std::atomic<bool> alive { true };
    std::unique_ptr<upic::PluginSession> session;
    std::unique_ptr<upic::PluginPresentation> presentation;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(UpicuitousAudioProcessor)
};
