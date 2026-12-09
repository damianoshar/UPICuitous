#include "PlaybackEngine.h"

#include <algorithm>

void PlaybackBufferSource::setBuffer (
    std::shared_ptr<const std::vector<float>> samples, int channels,
    double sampleRate)
{
    data = std::move (samples);
    channelCount = std::max (1, channels);
    (void) sampleRate;
    totalFrames = data != nullptr
        ? (juce::int64) (data->size() / (size_t) channelCount)
        : 0;
    reset();
}

void PlaybackBufferSource::reset()
{
    position = 0;
    finished = false;
}

void PlaybackBufferSource::getNextAudioBlock (
    const juce::AudioSourceChannelInfo& info)
{
    info.clearActiveBufferRegion();
    if (data == nullptr || position >= totalFrames)
    {
        finished = true;
        return;
    }

    const int frames = (int) std::min<juce::int64> (
        info.numSamples, totalFrames - position);
    auto* buffer = info.buffer;
    const int channels = std::min (channelCount, buffer->getNumChannels());
    for (int channel = 0; channel < channels; ++channel)
        for (int frame = 0; frame < frames; ++frame)
            buffer->setSample (channel, info.startSample + frame,
                               (*data)[(size_t) ((position + frame)
                                                 * channelCount + channel)]);

    position += frames;
    if (position >= totalFrames)
        finished = true;
}

void PlaybackBufferSource::setNextReadPosition (juce::int64 newPosition)
{
    position = std::clamp<juce::int64> (newPosition, 0, totalFrames);
    finished = position >= totalFrames;
}

PlaybackEngine::PlaybackEngine() = default;

PlaybackEngine::~PlaybackEngine()
{
    stop();
    if (opened)
    {
        deviceManager.removeAudioCallback (&player);
        deviceManager.closeAudioDevice();
    }
}

bool PlaybackEngine::open()
{
    if (opened)
        return true;
    error = deviceManager.initialiseWithDefaultDevices (0, 2);
    if (error.isNotEmpty())
        return false;
    deviceManager.addAudioCallback (&player);
    opened = true;
    return true;
}

bool PlaybackEngine::play (const guerrero::Composition& composition)
{
    if (! opened && ! open())
        return false;

    guerrero::OfflineRenderOptions options;
    options.sampleRate = 44100.0;
    options.channels = 2;
    const auto rendered = guerrero::renderComposition (composition, options);
    if (! rendered.success)
    {
        error = juce::String (rendered.error);
        return false;
    }

    buffer = std::make_shared<const std::vector<float>> (rendered.samples);
    source.setBuffer (buffer, 2, options.sampleRate);
    player.setSource (&source);
    return true;
}

void PlaybackEngine::stop()
{
    player.setSource (nullptr);
    source.reset();
}

bool PlaybackEngine::isPlaying() const
{
    return opened && player.getCurrentSource() != nullptr
           && ! source.isFinished();
}
