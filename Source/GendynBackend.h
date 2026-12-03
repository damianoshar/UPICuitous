#pragma once

//==============================================================================
// G1 of 13-GENDYN-ADAPTER-PLAN.md: the backend boundary.
//
// The host scheduler speaks note-on/off and a frequency; GENDYN is a mono
// oscillator. This header is the seam between them, deliberately small and
// JUCE-free so the scheduler can be tested with a fake and the real C-ABI
// backend (G2) can replace it without touching the renderer.
//
// The oscillator interface is per sample. The C-ABI backend will buffer
// internally (its render is block-shaped) and still meet this contract; the
// pitch is set at the renderer's control interval, not per sample.
//==============================================================================

#include <cstdint>
#include <memory>
#include <vector>

namespace upic
{
    namespace gendynbridge
    {
        class GendynOscillator
        {
        public:
            virtual ~GendynOscillator() = default;

            // Start a note: the seed makes the stochastic walk reproducible.
            virtual void reset (std::uint32_t seed) = 0;

            // Retune without restarting the walk (the host engine's rule).
            virtual void setFrequency (double hz) = 0;

            // One output sample.
            virtual float nextSample() = 0;
        };

        class GendynBackend
        {
        public:
            virtual ~GendynBackend() = default;

            // Called on the message thread (prepare); one instance per voice.
            virtual std::unique_ptr<GendynOscillator> create (double sampleRate) = 0;
        };

        //--------------------------------------------------------------------------
        // The fake: records what the renderer asked for and renders a constant,
        // so the note/pitch/seed contract is testable without GENDYN.
        //--------------------------------------------------------------------------
        struct GendynCall
        {
            double frequency = 0.0;
            std::uint32_t seed = 0;
        };

        class FakeGendynBackend;

        class FakeGendynOscillator : public GendynOscillator
        {
        public:
            explicit FakeGendynOscillator (FakeGendynBackend& owner) : backend (owner) {}

            void reset (std::uint32_t seed) override;
            void setFrequency (double hz) override { pending.frequency = hz; }
            float nextSample() override { return 0.5f; }

        private:
            FakeGendynBackend& backend;
            GendynCall pending;
        };

        class FakeGendynBackend : public GendynBackend
        {
        public:
            std::vector<GendynCall> calls;   // one entry per reset (note start)
            int created = 0;

            std::unique_ptr<GendynOscillator> create (double) override
            {
                ++created;
                return std::make_unique<FakeGendynOscillator> (*this);
            }
        };

        inline void FakeGendynOscillator::reset (std::uint32_t seed)
        {
            pending.seed = seed;
            backend.calls.push_back (pending);
        }
    }
}
