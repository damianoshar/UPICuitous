#pragma once

//==============================================================================
// P0.2b: render a Guerrero command stream into the host audio block.
//
// The scheduler's timing core (`GuerreroSchedule.h`) is message-thread code.
// This renderer is the audio-thread consumer: a fixed voice pool, a per-sample
// command cursor and no allocation, lock or message-thread work.
//
// Scheduling policy for this first slice:
//   - the composition timeline starts at sample zero when Play starts;
//   - Stop releases every voice at once (the host's transport fade owns the
//     click-free edge);
//   - a new published schedule, or a restart, resets the cursor;
//   - a seek does not re-position the composition yet (the host playhead is a
//     page time, not the composition's beat zero).
//
// The schedule travels as an immutable `GuerreroScheduleSnapshot` through the
// same `SnapshotHandover` the model uses: the message thread publishes, the
// audio thread takes, and deletion happens on the message thread.

#if GUERRERO_INTEGRATION

#include "GuerreroSchedule.h"
#include "ModelSnapshot.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace upic
{
    struct GuerreroScheduleSnapshot : SnapshotBase
    {
        std::vector<GuerreroCommand> commands;
        std::uint64_t generation = 0;
    };

    class GuerreroEventRenderer
    {
    public:
        void prepare (double sampleRate);
        void reset();

        // Mixes the schedule into the block. Returns true when a voice or a
        // command produced signal, so the caller can treat the block as
        // rendered (and apply the transport fades).
        bool render (const GuerreroScheduleSnapshot* schedule,
                     bool playing,
                     int numSamples,
                     float* left,
                     float* right);

    private:
        struct Voice
        {
            bool active = false;
            bool releasing = false;
            double phase = 0.0;
            double increment = 0.0;
            float gain = 0.0f;
            float envelope = 0.0f;
            std::int64_t eventId = 0;
            std::int64_t voiceId = 0;
            std::uint64_t startOrder = 0;
        };

        static constexpr int kMaxVoices = 64;

        void allNotesOff();
        void noteOn (const GuerreroCommand& command);
        void noteOff (const GuerreroCommand& command);

        std::array<Voice, kMaxVoices> voices {};
        double sampleRate = 44100.0;
        double attackStep = 1.0;
        double releaseStep = 1.0;

        std::uint64_t position = 0;
        std::size_t commandIndex = 0;
        std::uint64_t seenGeneration = 0;
        std::uint64_t voiceOrder = 0;
        bool wasPlaying = false;
    };
}

#endif // GUERRERO_INTEGRATION
