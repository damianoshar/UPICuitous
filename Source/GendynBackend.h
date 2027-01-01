#pragma once

//==============================================================================
// G1 and G2 of 13-GENDYN-ADAPTER-PLAN.md: the backend boundary.
//
// The host scheduler speaks note-on/off and a frequency; GENDYN is a mono
// oscillator. This header is the seam between them, deliberately small and
// JUCE-free so the scheduler can use either a test fake or the C ABI backend.
//
// The oscillator interface is per sample. The C ABI backend buffers blocks
// internally, and the renderer sets pitch at its control interval.
//==============================================================================

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

struct gendyn_oscillator;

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

        struct CAbi
        {
            unsigned (*version)() = nullptr;
            gendyn_oscillator* (*create) (double) = nullptr;
            void (*destroy) (gendyn_oscillator*) = nullptr;
            int (*configure) (gendyn_oscillator*, int, float, float, float) = nullptr;
            int (*reset) (gendyn_oscillator*, std::uint32_t) = nullptr;
            int (*render) (gendyn_oscillator*, float*, std::size_t) = nullptr;
        };

        class CAbiOscillator final : public GendynOscillator
        {
        public:
            CAbiOscillator (CAbi functions, gendyn_oscillator* handle, double rate,
                            std::shared_ptr<void> module)
                : api (functions), oscillator (handle), sampleRate (rate), library (std::move (module)) {}
            ~CAbiOscillator() override { api.destroy (oscillator); }

            void reset (std::uint32_t seed) override
            {
                cursor = samples.size();
                active = configured && api.reset (oscillator, seed) != 0;
            }

            void setFrequency (double hz) override
            {
                if (! std::isfinite (hz))
                {
                    configured = active = false;
                    return;
                }
                const auto bounded = (float) std::clamp (hz, 1.0, std::min (100000.0, 0.45 * sampleRate));
                configured = api.configure (oscillator, 12, 0.12f, 0.08f, bounded) != 0;
                active = active && configured;
            }

            float nextSample() override
            {
                if (! active)
                    return 0.0f;
                if (cursor == samples.size())
                {
                    if (api.render (oscillator, samples.data(), samples.size()) == 0)
                    {
                        active = false;
                        return 0.0f;
                    }
                    cursor = 0;
                }
                const auto sample = samples[cursor++];
                return std::isfinite (sample) ? std::clamp (sample, -1.0f, 1.0f) : 0.0f;
            }

        private:
            CAbi api;
            gendyn_oscillator* oscillator;
            double sampleRate;
            std::shared_ptr<void> library;
            std::array<float, 64> samples {};
            std::size_t cursor = samples.size();
            bool configured = false;
            bool active = false;
        };

        class CAbiBackend final : public GendynBackend
        {
        public:
            static std::unique_ptr<GendynBackend> open (CAbi api, std::shared_ptr<void> module = {})
            {
                if (! api.version || api.version() != 1 || ! api.create || ! api.destroy
                    || ! api.configure || ! api.reset || ! api.render)
                    return {};
                return std::unique_ptr<GendynBackend> (new CAbiBackend (api, std::move (module)));
            }

            std::unique_ptr<GendynOscillator> create (double sampleRate) override
            {
                if (! std::isfinite (sampleRate) || sampleRate < 1000.0 || sampleRate > 768000.0)
                    return {};
                auto* oscillator = api.create (sampleRate);
                if (oscillator == nullptr)
                    return {};
                return std::make_unique<CAbiOscillator> (api, oscillator, sampleRate, library);
            }

        private:
            CAbiBackend (CAbi functions, std::shared_ptr<void> module)
                : api (functions), library (std::move (module)) {}
            CAbi api;
            std::shared_ptr<void> library;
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
