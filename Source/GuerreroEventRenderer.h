#pragma once

//==============================================================================
// P0.2b: render a Guerrero command stream into the host audio block.
//
// The scheduler's timing core (`GuerreroSchedule.h`) is message-thread code.
// This renderer is the audio-thread consumer: a fixed voice pool, a per-sample
// command cursor and no allocation, lock or message-thread work.
//
// Scheduling policy:
//   - the composition timeline starts at sample zero when Play starts;
//   - Stop releases every voice at once (the host's transport fade owns the
//     click-free edge);
//   - a new published schedule, or a restart, resets the cursor;
//   - a seek, a page change or a forward wrap re-positions the composition
//     timeline and drops the sounding voices (guerreroTransportWrapped).
//
// The schedule travels as an immutable `GuerreroScheduleSnapshot` through the
// same `SnapshotHandover` the model uses: the message thread publishes, the
// audio thread takes, and deletion happens on the message thread.

#if GUERRERO_INTEGRATION

#include "GendynBackend.h"
#include "GuerreroSchedule.h"
#include "ModelSnapshot.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace upic
{
    // A page change or a forward playhead reset means the composition timeline
    // must re-start. Reverse motion is not a wrap.
    inline bool guerreroTransportWrapped (int pageBefore, int pageAfter,
                                          double playheadBefore,
                                          double playheadAfter,
                                          double rate) noexcept
    {
        return pageAfter != pageBefore
            || (rate >= 0.0 && playheadAfter < playheadBefore - 0.001);
    }

    struct GuerreroHostMaterial
    {
        int waveformId = 0;
        int envelopeId = 0;
        int mode = 0;          // 0 = Osc, 1 = Sample, 2 = Live, 3 = PM, 4 = GENDYN
        int sampleId = 0;
        double refFreq = 0.0;

        // PM material (mode 3). The event voice plays the HOST's chain: a
        // serial stack of 2 or 4 operators, the top one carrying the
        // feedback, each operator modulating the one below it. The depths
        // are radians of phase deviation, as in the host engine, so an
        // event note and a drawn PM arc are the same instrument.
        //
        // The first stage is the toolbar's ratio and index; the deeper
        // stages are the host's per-stage values (the selected arc's, or
        // the model's defaults).
        double pmRatio = 2.0;    // stage 1 ratio
        double pmIndex = 1.5;    // stage 1 depth
        double pmR2 = 2.0;       // stage 2 ratio
        double pmR3 = 3.0;       // stage 3 ratio
        double pmI2 = 1.0;       // stage 2 depth
        double pmI3 = 1.0;       // stage 3 depth
        double pmFeedback = 0.0;
        int pmOps = 2;
        int pmIndexEnvId = 0;    // the envelope shaping the index (0 = the amp envelope)
    };

    struct GuerreroVoiceMaterial
    {
        std::int64_t voiceId = 0;
        GuerreroHostMaterial material;
    };

    struct GuerreroScheduleSnapshot : SnapshotBase
    {
        std::vector<GuerreroCommand> commands;
        std::vector<GuerreroVoiceMaterial> voiceMaterials;
        std::uint64_t generation = 0;
        GuerreroHostMaterial material;   // default for voices without an entry
    };

    class GuerreroEventRenderer
    {
    public:
        void prepare (double sampleRate);
        void reset();

        // Re-position the composition timeline to `seconds`. Called from the
        // audio thread when the host seeks or changes page; the next block
        // applies the seek and drops any sounding voices.
        void seek (double seconds);

        // G1: install the GENDYN backend (the fake in tests, the C ABI in G2).
        // One oscillator per voice is created here, on the message thread.
        // Without a backend, mode 4 falls back to the preview sine.
        void setGendynBackend (std::unique_ptr<gendynbridge::GendynBackend> backend);

        // Mixes the schedule into the block. The snapshot supplies the host
        // waveform/envelope bank; a missing snapshot or material falls back to
        // the preview sine. Returns true when a voice or a command produced
        // signal, so the caller can treat the block as rendered.
        bool render (const GuerreroScheduleSnapshot* schedule,
                     const ModelSnapshot* snapshot,
                     bool playing,
                     int numSamples,
                     float* left,
                     float* right);

    private:
        struct Voice
        {
            bool active = false;
            bool releasing = false;
            double phase01 = 0.0;   // one cycle = 1
            double increment = 0.0; // cycles per sample
            float gain = 0.0f;
            float envelope = 0.0f;  // built-in attack/release
            std::int64_t eventId = 0;
            bool secondLayer = false;
            std::int64_t voiceId = 0;
            std::uint64_t startOrder = 0;

            int waveformId = 0;
            int envelopeId = 0;
            int mode = 0;
            int sampleId = 0;
            std::uint64_t noteStart = 0;
            std::uint64_t noteEnd = 0;
            const upic::Waveform* wave = nullptr;
            const upic::Envelope* hostEnvelope = nullptr;

            const upic::SampleSlot* sample = nullptr;
            double samplePos = 0.0;
            double sampleIncrement = 1.0;
            bool sampleReverse = false;

            // GENDYN (mode 4): one oscillator per voice, created in prepare.
            std::unique_ptr<gendynbridge::GendynOscillator> gendyn;

            // The PM chain: one phase per operator (in radians, as in the
            // host engine), the feedback's previous output, the per-stage
            // ratios and the per-stage depths. Index 0 is the carrier.
            double pmPhase[4] = { 0.0, 0.0, 0.0, 0.0 };
            double pmPrev[4] = { 0.0, 0.0, 0.0, 0.0 };
            double pmRatios[4] = { 1.0, 2.0, 2.0, 3.0 };
            double pmDepths[4] = { 0.0, 1.5, 1.0, 1.0 };
            double pmFeedback = 0.0;
            int pmOps = 2;
            int pmIndexEnvId = 0;
            const upic::Envelope* indexEnvelope = nullptr;
        };
        static constexpr int kMaxVoices = 64;

        void allNotesOff();
        void noteOn (const GuerreroCommand& command,
                     const GuerreroHostMaterial& material,
                     const ModelSnapshot* snapshot);
        void noteOff (const GuerreroCommand& command);
        void resolveMaterial (Voice& voice, const ModelSnapshot* snapshot);

        std::array<Voice, kMaxVoices> voices {};
        std::unique_ptr<gendynbridge::GendynBackend> gendynBackend;
        double sampleRate = 44100.0;
        double attackStep = 1.0;
        double releaseStep = 1.0;

        std::uint64_t position = 0;
        std::size_t commandIndex = 0;
        bool seekPending = false;
        std::uint64_t seenGeneration = 0;
        std::uint64_t voiceOrder = 0;
        bool wasPlaying = false;
    };
}

#endif // GUERRERO_INTEGRATION
