#pragma once

//==============================================================================
// U9: the additive voice - a bank of partials that tracks the arc it belongs to.
//
// The machine's additive synthesis is the second of the two things a UPIC
// oscillator could be: a stored waveform, or a sum of partials whose
// frequencies follow the drawn pitch curve. The host already has the first one
// as a *baked* wave - Source/WaveformShapes.h sums a list of partials into a
// cycle (additiveSampleAt, additiveCycle, additiveCycleNormalized) and the
// material strip hands that cycle to a wavetable. What it has never had is the
// live form: a bank whose partials are re-derived from the arc's own frequency
// every sample, so a glissando moves the timbre with the pitch instead of
// dragging a fixed spectrum underneath it.
//
// The size of the bank is not invented here. Pape's account of the machine
// (Computer Music Journal 15(1), 1991, p.191) gives a page on the order of
// sixty-four oscillators, which is the figure this header caps a bank at. It is
// a different sixty-four from the one in Xenakis's own chapter of Formalized
// Music - sixty-four *stored waveforms* of 4K entries each, a wavetable library
// rather than a voice count - and the two must not be conflated in either
// direction. Médigue's pages describe the same allocation as a per-page budget
// of simultaneous voices, which is why the limit below belongs to the bank and
// not to the piece.
//
// The header is free of JUCE on purpose, exactly like PhaseModulation.h: the
// bank is data and the sum is arithmetic, and both can be checked without a
// window. The engine and the event renderer share the one VoiceState below, so
// the live path and the offline path cannot drift into different timbres.

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace upic::additive
{
    // The page-level ceiling on one voice's partials: Pape's figure for the
    // whole page, applied to a single arc so that one arc cannot spend the
    // page's allocation on its own and starve the rest of the score.
    constexpr int kMaxPartials = 64;

    // The domains a partial's numbers are clamped against.
    constexpr double kRatioMin = 0.25;      // a quarter of the arc's frequency
    constexpr double kRatioMax = 64.0;      // sixty-four times it
    constexpr double kAmplitudeMin = -1.0;  // a negative partial is a flipped one
    constexpr double kAmplitudeMax = 1.0;
    constexpr double kDefaultRatioStep = 1.0;
    constexpr double kDefaultAmplitudeStep = 0.5;

    // The tilt's domain. The voice itself accepts any rolloff - it is only a
    // divisor in the amplitude - so this is the range a file and a knob are
    // read inside: below it the bank is flat, above it one partial is left
    // standing, and a negative tilt is a file that meant something else.
    constexpr double kRolloffMin = 0.0;
    constexpr double kRolloffMax = 8.0;

    /** One partial of a bank, expressed relative to the arc it rides on. */
    struct Partial
    {
        double ratio = 1.0;     // partial frequency = ratio * the arc's frequency
        double amplitude = 0.0; // weight in the sum, clamped to [-1, 1]
        double startPhase = 0.0; // turns (0..1), not radians, so a bank can be typed
    };

    /** A bank ready to sound. `count` partials are live; the rest are padding. */
    struct VoiceSettings
    {
        int count = 0;
        std::array<Partial, kMaxPartials> partials {};
        bool normalise = true; // divide by the summed weight so a wide bank stays in range
    };

    /**
     * The one door a bank comes through. Every number is clamped rather than
     * trusted, because the caller is a file, a text field, or a curve the user
     * dragged: `count` outside the ceiling is the difference between a voice and
     * a page that cannot render, and an unnormalised sum of sixty-four unit
     * partials is sixty-four times full scale.
     */
    inline VoiceSettings voiceSettings (const Partial* src, int n, bool shouldNormalise = true)
    {
        VoiceSettings s;
        s.count = std::clamp (n, 0, kMaxPartials);
        s.normalise = shouldNormalise;
        for (int k = 0; k < s.count; ++k)
        {
            const Partial p = src != nullptr ? src[(size_t) k] : Partial {};
            s.partials[(size_t) k] = {
                std::clamp (p.ratio, kRatioMin, kRatioMax),
                std::clamp (p.amplitude, kAmplitudeMin, kAmplitudeMax),
                p.startPhase - std::floor (p.startPhase)
            };
        }
        return s;
    }

    /** The bank of the first `n` harmonics, each at 1/k weight - the sawtooth series. */
    inline VoiceSettings harmonicBank (int n, double rolloff = kDefaultAmplitudeStep)
    {
        std::array<Partial, kMaxPartials> built {};
        const int count = std::clamp (n, 0, kMaxPartials);
        for (int k = 0; k < count; ++k)
            built[(size_t) k] = { kDefaultRatioStep * (k + 1),
                         1.0 / (1.0 + rolloff * k),
                         0.0 };
        return voiceSettings (built.data(), count, true);
    }

    /**
     * The state of one sounding bank. The phases are per partial and advance with
     * the arc's own frequency, which is the whole difference between this and a
     * wavetable: a wavetable's spectrum is fixed at bake time, a bank's is not.
     */
    struct VoiceState
    {
        std::array<double, kMaxPartials> phase {};

        // Seed from the bank's own start phases. Called when a voice is taken from
        // the pool, so a reused slot does not continue an earlier arc's waveform.
        inline void reset (const VoiceSettings& settings) noexcept
        {
            constexpr double twoPi = 6.283185307179586476925286766559;
            for (int k = 0; k < settings.count; ++k)
                phase[(size_t) k] = twoPi * settings.partials[(size_t) k].startPhase;
            for (size_t k = (size_t) settings.count; k < phase.size(); ++k)
                phase[(size_t) k] = 0.0;
        }

        /**
         * One sample of the sum. `frequency` is the arc's frequency at this
         * instant, so a drawn curve moves every partial with it. `shape` lets the
         * voice use the app's own band-limited cycle instead of std::sin, the same
         * way the PM carrier does; without it the partials are pure sines.
         */
        template <typename Waveform>
        float nextSample (const VoiceSettings& settings, double frequency,
                          double inverseSampleRate, const Waveform* shape) noexcept
        {
            constexpr double twoPi = 6.283185307179586476925286766559;
            double sum = 0.0;
            double weight = 0.0;
            for (int k = 0; k < settings.count; ++k)
            {
                const Partial& p = settings.partials[(size_t) k];
                const double sample = shape != nullptr
                    ? (double) shape->valueAt ((float) wrap01 (phase[(size_t) k] / twoPi))
                    : std::sin ((float) phase[(size_t) k]);
                sum += p.amplitude * sample;
                weight += std::abs (p.amplitude);
                phase[(size_t) k] += twoPi * (frequency * p.ratio) * inverseSampleRate;
                if (phase[(size_t) k] >= twoPi)
                    phase[(size_t) k] -= twoPi * std::floor (phase[(size_t) k] / twoPi);
            }
            if (settings.normalise && weight > 1.0)
                sum /= weight;
            return (float) sum;
        }

        static inline double wrap01 (double turns) noexcept
        {
            return turns >= 0.0 ? turns - std::floor (turns) : 0.0;
        }
    };

    //---------------------------------------------------------------------------
    // The named banks. Like the PM presets, an item is either one of these or the
    // user's own bank, and the table - not an if-chain in a widget - owns what each
    // name means. The counts stop at Pape's figure, and each entry says why it is
    // shaped the way it is.

    struct Preset
    {
        const char* name = "";
        int count = 1;
        double ratioBase = 1.0; // partial k sits at ratioBase * (k + 1), or * (2k + 1)
        double rolloff = 0.5;   // amplitude falls as 1 / (1 + rolloff * k)
        bool oddOnly = false;
        bool normalise = true;  // a wide bank is divided by its own weight unless told not to
    };

    inline const std::vector<Preset>& presets()
    {
        static const std::vector<Preset> table {
            { "Unison",        1,  1.00, 0.00, false }, // the fundamental alone
            { "Harmonic 8",    8,  1.00, 0.50, false }, // the sawtooth series, short
            { "Odd harmonics", 8,  1.00, 0.50, true  }, // the square-wave series, short
            { "Clarinet",      8,  1.00, 1.25, true  }, // odd series thinned at the top
            { "Stretched 12",  12, 2.76, 0.90, false }, // a stretched series, not a claim
                                                         // about any particular struck body
            { "Full bank",     64, 1.00, 1.00, false }, // Pape's figure, all at once
        };
        return table;
    }

    /** The bank a named preset writes. One rule, used by the panel and by the file. */
    inline VoiceSettings voiceSettings (const Preset& preset)
    {
        std::array<Partial, kMaxPartials> built {};
        const int count = std::clamp (preset.count, 0, kMaxPartials);
        for (int k = 0; k < count; ++k)
        {
            const double index = preset.oddOnly ? (2.0 * k + 1.0) : (double) (k + 1);
            built[(size_t) k] = { preset.ratioBase * index,
                         1.0 / (1.0 + preset.rolloff * k),
                         0.0 };
        }
        return voiceSettings (built.data(), count, preset.normalise);
    }
}
