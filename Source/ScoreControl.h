#pragma once
#include <JuceHeader.h>
#include <array>

namespace upic::scoreOsc
{
    // The score owns pitch. A receiver must not transpose the target a second time.
    inline constexpr auto transport = "/upic/v1/transport";
    inline constexpr auto arc = "/upic/v1/arc";
    inline constexpr int port = 9001;
    inline constexpr int periodMs = 10;
    inline constexpr int timeoutMs = 150;

    struct Voice { int id; float hz, env; };
    struct Frame
    {
        int page = 0, count = 0;
        double position = 0;
        float bpm = 0;
        bool playing = false;
        std::array<Voice, 128> voices {};
    };

    // Producer scratch owned by the audio thread. No allocation, locks or sockets.
    struct Block
    {
        std::array<Frame, 32> frames;
        int size = 0;
        double untilNext = 0;

        void begin (int page, double position, double bpm, double rate, double sr, int samples)
        {
            size = 0;
            const double interval = juce::jmax (1.0, sr * periodMs / 1000.0);
            while (untilNext < samples && size < (int) frames.size())
            {
                auto& f = frames[(size_t) size++];
                f.page = page;
                f.count = 0;
                f.bpm = (float) bpm;
                f.position = position + untilNext * rate / sr;
                f.playing = true;
                untilNext += interval;
            }
            untilNext = juce::jmax (0.0, untilNext - samples);
        }
    };
}
