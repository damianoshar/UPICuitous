#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "PieceLimits.h"

//==============================================================================
// v1.33.4 (M18): the VST3 wrapper only declares a MIDI input bus when the
// build asked for one (NEEDS_MIDI_INPUT in Plugin/CMakeLists.txt). The
// processor consumes the host's MIDI and says acceptsMidi() == true, so the
// two have to agree - otherwise the host never sends a note and the MIDI
// scrub transport (UPIC-28) can never be reached.
#if defined(JucePlugin_Build_VST3) && JucePlugin_Build_VST3
 #if ! defined(JucePlugin_WantsMidiInput) || ! JucePlugin_WantsMidiInput
  #error "the VST3 declares no MIDI input bus but the processor consumes MIDI: set NEEDS_MIDI_INPUT TRUE in Plugin/CMakeLists.txt"
 #endif
#endif

//==============================================================================
UpicuitousAudioProcessor::UpicuitousAudioProcessor()
    : juce::AudioProcessor(BusesProperties()
          .withInput("Input", juce::AudioChannelSet::stereo(), true)
          .withOutput("Output", juce::AudioChannelSet::stereo(), true))
{
    session = std::make_unique<upic::PluginSession>();

    // v1.16: the component knows what latency the current page needs (the
    // live path is delayed, the score paths are not) - it publishes it from
    // the message thread, and JUCE tells the host when the value changes.
    // v1.33.4 (H10): the callback checks the alive flag, so a timer tick
    // that lands while the host is tearing the processor down cannot call
    // into a dying object.
    session->setLatencyCallback ([this](int samples)
    {
        if (alive.load (std::memory_order_relaxed))
            setHostLatency (samples);
    });
}

UpicuitousAudioProcessor::~UpicuitousAudioProcessor()
{
    alive.store (false, std::memory_order_relaxed);
}

//==============================================================================
void UpicuitousAudioProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    session->prepareToPlay(samplesPerBlock, sampleRate);
    session->setInputChannelCount (getTotalNumInputChannels());
}

void UpicuitousAudioProcessor::releaseResources()
{
    session->releaseResources();
}

bool UpicuitousAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    const auto& out = layouts.getMainOutputChannelSet();
    if (out.size() < 1 || out.size() > upic::limits::kMaxChannels
        || out.getAmbisonicOrder() >= 0)
        return false;
    const auto& in = layouts.getMainInputChannelSet();
    return in == juce::AudioChannelSet::disabled()
        || in == juce::AudioChannelSet::mono()
        || in == juce::AudioChannelSet::stereo();
}

void UpicuitousAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer,
                                            juce::MidiBuffer& midiMessages)
{
    juce::ScopedNoDenormals noDenormals;

    // v1.33.4 (H3): the host's transport. The playhead is read here, in the
    // audio callback where the host hands it over, and passed to the session
    // as plain numbers - the component acts on them on the message thread,
    // so the audio thread never touches the UI.
    //
    // A host that does not offer a playhead says so ("known" = false) and the
    // app keeps its own transport.
    upic::PluginHostTransport transport;
    if (auto* hostPlayHead = getPlayHead())
    {
        if (const auto pos = hostPlayHead->getPosition())
        {
            // the host may leave the time unset (it knows the position in
            // samples but not in seconds) - then the position is 0
            transport.known = true;
            transport.playing = pos->getIsPlaying();
            if (const auto t = pos->getTimeInSeconds())
                transport.positionSec = *t;
        }
    }

    // The host buffer follows the in-place convention: channel k carries
    // input k on entry and takes the render on exit - exactly like the device
    // callback buffer of the stand-alone app. So the component's input tap
    // (monitor, capture, mode-2 arcs) and the render run unchanged; only the
    // channel counts have to come from the host's bus layout.
    auto inBus  = getBusBuffer (buffer, true, 0);
    auto outBus = getBusBuffer (buffer, false, 0);
    session->processBlock (buffer, inBus, outBus, midiMessages, transport);
}

//==============================================================================
juce::AudioProcessorEditor* UpicuitousAudioProcessor::createEditor()
{
    return new UpicuitousAudioProcessorEditor(*this);
}

void UpicuitousAudioProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    session->getStateInformation (destData);
}

void UpicuitousAudioProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    session->setStateInformation (data, sizeInBytes);
}

//==============================================================================
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new UpicuitousAudioProcessor();
}

juce::Component& UpicuitousAudioProcessor::editorContent()
{
    if (! presentation) presentation = session->attachPresentation (&upic::makePresentation);
    return presentation->content();
}
