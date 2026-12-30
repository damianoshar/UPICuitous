#pragma once

// Real-time lab audition: the shared offline renderer fills an interleaved
// buffer, and a buffer source streams it through a JUCE audio device. The
// buffer source is separate so the cursor can be checked without a device.

#include "guerrero/core/OfflineRender.h"
#include "guerrero/core/Types.h"

#include <JuceHeader.h>

#include <atomic>
#include <cstdint>
#include <memory>
#include <vector>

class PlaybackBufferSource : public juce::PositionableAudioSource
{
public:
    PlaybackBufferSource() = default;

    void setBuffer (std::shared_ptr<const std::vector<float>> samples,
                    int channels, double sampleRate, bool repeat = false);
    void reset();

    bool isFinished() const { return finished.load(); }

    void prepareToPlay (int, double) override {}
    void releaseResources() override {}
    void getNextAudioBlock (const juce::AudioSourceChannelInfo& info) override;
    void setNextReadPosition (juce::int64 newPosition) override;
    juce::int64 getNextReadPosition() const override { return position; }
    juce::int64 getTotalLength() const override { return totalFrames; }
    bool isLooping() const override { return repeating; }

private:
    std::shared_ptr<const std::vector<float>> data;
    int channelCount = 2;
    bool repeating = false;
    juce::int64 totalFrames = 0;
    juce::int64 position = 0;
    std::atomic<bool> finished { false };
};

class PlaybackEngine
{
public:
    PlaybackEngine();
    ~PlaybackEngine();

    bool open();
    bool play (const guerrero::Composition& composition,
               guerrero::OfflineRenderTimbre timbre = guerrero::OfflineRenderTimbre::Sine,
               bool repeat = false);
    void stop();

    bool isPlaying() const;
    double lengthSeconds() const;
    double positionSeconds() const;
    void seekSeconds (double seconds);
    const juce::String& lastError() const { return error; }

private:
    juce::AudioDeviceManager deviceManager;
    juce::AudioSourcePlayer player;
    PlaybackBufferSource source;
    std::shared_ptr<const std::vector<float>> buffer;
    juce::String error;
    double sampleRateValue = 44100.0;
    bool opened = false;
};
