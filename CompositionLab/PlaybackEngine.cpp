#include "PlaybackEngine.h"

#include <algorithm>

void PlaybackBufferSource::setBuffer (
    std::shared_ptr<const std::vector<float>> samples, int channels,
    double sampleRate, bool repeat)
{
    data = std::move (samples);
    channelCount = std::max (1, channels);
    (void) sampleRate;
    totalFrames = data != nullptr
        ? (juce::int64) (data->size() / (size_t) channelCount)
        : 0;
    repeating = repeat && totalFrames > 0;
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
    if (totalFrames == 0 || (! repeating && position >= totalFrames))
    {
        finished = true;
        return;
    }

    const int frames = repeating ? info.numSamples : (int) std::min<juce::int64> (
        info.numSamples, totalFrames - position);
    auto* buffer = info.buffer;
    const int channels = std::min (channelCount, buffer->getNumChannels());
    for (int channel = 0; channel < channels; ++channel)
        for (int frame = 0; frame < frames; ++frame)
            buffer->setSample (channel, info.startSample + frame,
                               (*data)[(size_t) ((repeating ? (position + frame) % totalFrames : position + frame)
                                                 * channelCount + channel)]);

    position += frames;
    if (repeating)
        position %= totalFrames;
    else if (position >= totalFrames)
        finished = true;
}

void PlaybackBufferSource::setNextReadPosition (juce::int64 newPosition)
{
    position = std::clamp<juce::int64> (newPosition, 0, totalFrames);
    if (repeating && position == totalFrames)
        position = 0;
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

bool PlaybackEngine::play (const guerrero::Composition& composition, guerrero::OfflineRenderTimbre timbre, bool repeat)
{
    if (! opened && ! open())
        return false;

    guerrero::OfflineRenderOptions options;
    options.sampleRate = 44100.0;
    options.channels = 2;
    options.timbre = timbre;
    const auto rendered = guerrero::renderComposition (composition, options);
    if (! rendered.success)
    {
        error = juce::String (rendered.error);
        return false;
    }

    player.setSource (nullptr);
    buffer = std::make_shared<const std::vector<float>> (rendered.samples);
    sampleRateValue = options.sampleRate;
    source.setBuffer (buffer, 2, options.sampleRate, repeat);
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

double PlaybackEngine::lengthSeconds() const
{
    if (buffer == nullptr || sampleRateValue <= 0.0)
        return 0.0;
    return (double) buffer->size() / 2.0 / sampleRateValue;
}

double PlaybackEngine::positionSeconds() const
{
    if (sampleRateValue <= 0.0)
        return 0.0;
    return (double) source.getNextReadPosition() / sampleRateValue;
}

void PlaybackEngine::seekSeconds (double seconds)
{
    const auto frames = (juce::int64) std::llround (
        juce::jlimit (0.0, lengthSeconds(), seconds) * sampleRateValue);
    source.setNextReadPosition (frames);
}
