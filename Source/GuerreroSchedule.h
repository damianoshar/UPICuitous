#pragma once

//==============================================================================
// P0: the Guerrero event scheduler's timing core.
//
// A `MusicalEvent` is exact rational beats plus a quarter-tone pitch (or a
// rest). The host's audio timeline is samples. This header owns the conversion
// between them and the bounded command stream an audio engine can consume:
//
//   composition.tempoMap + event beats
//        -> seconds (integrated across tempo segments)
//        -> sample offsets
//        -> NoteOn / NoteOff commands
//
// The builder runs on the message thread and allocates. The cursor is the
// audio-thread side: after construction/reset it only advances an index, so
// `peek`, `advance`, `atEnd` and `stop` allocate and lock nothing.
//
// This is the timing and ownership contract, not the synthesis wiring. The
// audio engine still has to render a command; that integration is a separate
// step.
//
// Invariants:
//   - commands are sorted by sample time;
//   - at the same sample, NoteOff precedes NoteOn (no stuck/re-triggered voice
//     from a release and an attack sharing a boundary);
//   - a rest produces no command and is counted;
//   - a failed build returns an empty command stream (never a partial one);
//   - the command limit is enforced before the stream is published.

#if GUERRERO_INTEGRATION

#include "guerrero/core/Types.h"

#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace upic
{
    enum class GuerreroCommandKind
    {
        NoteOn,
        NoteOff
    };

    struct GuerreroCommand
    {
        std::uint64_t sample = 0;
        std::uint64_t durationSamples = 0;   // NoteOn: length; NoteOff: zero
        GuerreroCommandKind kind = GuerreroCommandKind::NoteOn;
        std::int64_t voiceId = 0;
        std::int64_t eventId = 0;
        double frequencyHz = 0.0;
        float velocity = 1.0f;
        bool secondLayer = false;
        guerrero::SustainPlayback sustain {};
    };

    struct GuerreroScheduleOptions
    {
        double sampleRate = 44100.0;
        double a4Hz = 440.0;

        // A composition with no tempo map is rejected unless the caller says
        // which tempo the beats are in. This keeps a missing map from silently
        // becoming 120 BPM in one place and something else elsewhere.
        std::optional<double> fallbackBpm;

        // Two commands per sounded pitch. The builder refuses a stream over
        // this limit rather than truncating it.
        std::size_t maxCommands = 100000;
    };

    struct GuerreroScheduleResult
    {
        bool success = false;
        std::string error;
        std::vector<GuerreroCommand> commands;
        std::size_t rests = 0;
    };

    // Build the command stream for the composition's events. The composition
    // must validate; the tempo map must start at beat zero (or a fallback BPM
    // must be supplied when the map is empty).
    GuerreroScheduleResult buildGuerreroSchedule (
        const guerrero::Composition& composition,
        const GuerreroScheduleOptions& options = {});

    // The audio-thread cursor. It owns an immutable command vector; reset()
    // seeks to the first command at or after a sample, and stop() drops the
    // remaining commands. stop() does not synthesize note-offs: the audio
    // engine must all-notes-off when it stops consuming.
    class GuerreroScheduleCursor
    {
    public:
        GuerreroScheduleCursor() = default;
        explicit GuerreroScheduleCursor (std::vector<GuerreroCommand> commands)
            : commands_ (std::move (commands)) {}

        void reset (std::uint64_t fromSample = 0);

        const GuerreroCommand* peek() const noexcept
        {
            return next_ < commands_.size() ? &commands_[next_] : nullptr;
        }

        void advance() noexcept
        {
            if (next_ < commands_.size())
                ++next_;
        }

        bool atEnd() const noexcept { return next_ >= commands_.size(); }
        std::size_t remaining() const noexcept { return commands_.size() - next_; }
        void stop() noexcept { next_ = commands_.size(); }

    private:
        std::vector<GuerreroCommand> commands_;
        std::size_t next_ = 0;
    };
}

#endif // GUERRERO_INTEGRATION
