#pragma once

//==============================================================================
// D16: the waveform editor's shape tools and additive partials.
//
// The waveform editor edits one cycle of a wavetable. Its presets have always
// been four generators and a noise table (Source/Waveform.h); this helper is
// the same arithmetic, moved to the edge where it can be checked without a
// window, plus the whole-wave commands and the additive partials editor.
//
// The helper holds no widget and no document. It works on a plain sample
// buffer - the wave's `samples` - so the model stays what it is:
//
//   - a shape is the wave's default size and replaces the buffer, exactly as
//     the Sine/Saw/Square/Triangle presets always have;
//   - a whole-wave command transforms the buffer in place and keeps its
//     length, so an imported 4096-sample table stays 4096 samples;
//   - the additive cycle rebuilds the buffer from a partial list, with each
//     harmonic's amplitude and phase.
//
// The generators mirror Source/Waveform.h body for body. The partial sum is
//
//     y[i] = sum over k of amplitude[k] * sin(2*pi*(k*i/n + phase[k]))
//
// where `k` is the harmonic number (1 for the fundamental), `i/n` is the
// cycle's phase in turns, and `phase[k]` is also in turns (cycles), not
// radians. The normalized synthesis scales the sum so its peak is just under
// full scale (kNormalPeak), and a silent sum stays silent rather than
// dividing by zero.
//
// The noise table is seeded with a small standard-only generator. The same
// seed and length give the same table on every platform and every run.
//==============================================================================

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <vector>

#include "UpicConstants.h"

namespace upic
{
    namespace wave_shapes
    {
        constexpr double kPi = 3.14159265358979323846;
        constexpr double kTwoPi = 2.0 * kPi;
        // The default noise seed: the same table every time, as a stored
        // waveform must be.
        constexpr unsigned kDefaultSeed = 22222u;
        // The normalized additive cycle's peak: just under full scale.
        constexpr float kNormalPeak = 0.999f;
        // The silence guard: a peak at or below this is not scaled.
        constexpr float kSilence = 1.0e-6f;

        //================ what the shape row can make ========================
        enum class Shape : int
        {
            Sine = 0,
            Square,
            Saw,
            Triangle,
            Noise,
            count
        };

        inline const char* shapeName (Shape shape) noexcept
        {
            switch (shape)
            {
                case Shape::Sine:     return "Sine";
                case Shape::Square:   return "Square";
                case Shape::Saw:      return "Saw";
                case Shape::Triangle: return "Triangle";
                case Shape::Noise:    return "Noise";
                case Shape::count:
                default:              return "";
            }
        }

        //================ the whole-wave commands ============================
        enum class WholeWave : int
        {
            Normalize = 0,
            Invert,
            Reverse,
            RemoveDc,
            Smooth,
            count
        };

        inline const char* wholeWaveName (WholeWave op) noexcept
        {
            switch (op)
            {
                case WholeWave::Normalize: return "Normalize";
                case WholeWave::Invert:    return "Invert";
                case WholeWave::Reverse:   return "Reverse";
                case WholeWave::RemoveDc:  return "Remove DC";
                case WholeWave::Smooth:    return "Smooth";
                case WholeWave::count:
                default:                   return "";
            }
        }

        //================ the generators =====================================
        // They are the formulas Source/Waveform.h's presets have always used.
        inline void makeSine (std::vector<float>& out, int n)
        {
            out.assign ((size_t) (n > 0 ? n : 0), 0.0f);
            for (int i = 0; i < n; ++i)
                out[(size_t) i] = (float) std::sin (kTwoPi * (double) i / (double) n);
        }

        inline void makeSaw (std::vector<float>& out, int n)
        {
            out.assign ((size_t) (n > 0 ? n : 0), 0.0f);
            for (int i = 0; i < n; ++i)
                out[(size_t) i] = 2.0f * (float) i / (float) n - 1.0f;
        }

        inline void makeSquare (std::vector<float>& out, int n)
        {
            out.assign ((size_t) (n > 0 ? n : 0), 0.0f);
            for (int i = 0; i < n; ++i)
                out[(size_t) i] = (i < n / 2) ? 1.0f : -1.0f;
        }

        inline void makeTriangle (std::vector<float>& out, int n)
        {
            out.assign ((size_t) (n > 0 ? n : 0), 0.0f);
            for (int i = 0; i < n; ++i)
            {
                const float p = (float) i / (float) n;
                out[(size_t) i] = p < 0.25f ? p * 4.0f
                                : (p < 0.75f ? 2.0f - p * 4.0f
                                             : p * 4.0f - 4.0f);
            }
        }

        /** A deterministic noise table in [-1, 1).
            xorshift32 is the whole generator: the state is the seed (zero is
            replaced by a fixed non-zero state) and every step writes 24 bits
            into the table. Same seed and same length, same table.
        */
        inline void makeNoise (std::vector<float>& out, int n, unsigned seed)
        {
            out.assign ((size_t) (n > 0 ? n : 0), 0.0f);
            std::uint32_t state = (std::uint32_t) seed;
            if (state == 0u) state = 2654435769u;   // the golden-ratio constant
            for (int i = 0; i < n; ++i)
            {
                state ^= state << 13;
                state ^= state >> 17;
                state ^= state << 5;
                const std::uint32_t bits = state >> 8;   // 24 bits
                out[(size_t) i] = (float) ((double) bits / 16777216.0 * 2.0 - 1.0);
            }
        }

        /** The samples of one shape. The noise shape takes its seed; the
            other shapes ignore it.
        */
        inline std::vector<float> shapeSamples (Shape shape, int n,
                                                unsigned seed = kDefaultSeed)
        {
            std::vector<float> out;
            switch (shape)
            {
                case Shape::Sine:     makeSine (out, n); break;
                case Shape::Square:   makeSquare (out, n); break;
                case Shape::Saw:      makeSaw (out, n); break;
                case Shape::Triangle: makeTriangle (out, n); break;
                case Shape::Noise:    makeNoise (out, n, seed); break;
                case Shape::count:
                default:              out.assign ((size_t) (n > 0 ? n : 0), 0.0f); break;
            }
            return out;
        }

        //================ the additive partials ==============================
        /** One harmonic: its amplitude and its phase in turns (cycles). */
        struct Partial
        {
            float amplitude = 0.0f;
            float phase = 0.0f;
        };

        /** The partial list from the editor's fields: the first `count`
            harmonics. A missing amplitude or phase is zero, and a count
            below one gives no partials.
        */
        inline std::vector<Partial> partialsFromLists (
            int count, const std::vector<float>& amplitudes,
            const std::vector<float>& phases)
        {
            const int n = count > 0 ? count : 0;
            std::vector<Partial> out ((size_t) n);
            for (int i = 0; i < n; ++i)
            {
                out[(size_t) i].amplitude = (size_t) i < amplitudes.size()
                                                ? amplitudes[(size_t) i] : 0.0f;
                out[(size_t) i].phase = (size_t) i < phases.size()
                                            ? phases[(size_t) i] : 0.0f;
            }
            return out;
        }

        /** The raw sum at one sample. A harmonic k (one-based) contributes
            amplitude * sin(2*pi*(k*i/n + phase)), phase in turns.
        */
        inline float additiveSampleAt (const std::vector<Partial>& partials,
                                       int n, int i)
        {
            if (n <= 0) return 0.0f;
            double sum = 0.0;
            for (size_t k = 0; k < partials.size(); ++k)
            {
                const double harmonic = (double) (k + 1);
                sum += (double) partials[k].amplitude
                       * std::sin (kTwoPi
                                   * (harmonic * (double) i / (double) n
                                      + (double) partials[k].phase));
            }
            return (float) sum;
        }

        /** The raw sum over the whole cycle. */
        inline std::vector<float> additiveCycle (const std::vector<Partial>& partials,
                                                 int n)
        {
            std::vector<float> out ((size_t) (n > 0 ? n : 0), 0.0f);
            for (int i = 0; i < n; ++i)
                out[(size_t) i] = additiveSampleAt (partials, n, i);
            return out;
        }

        /** The sum scaled so its peak is `peak` (just under full scale). A
            silent sum stays silent; there is no division by zero.
        */
        inline std::vector<float> additiveCycleNormalized (
            const std::vector<Partial>& partials, int n,
            float peak = kNormalPeak)
        {
            auto out = additiveCycle (partials, n);
            float maximum = 0.0f;
            for (auto s : out) maximum = std::max (maximum, std::abs (s));
            if (maximum > kSilence && peak > 0.0f)
                for (auto& s : out) s = s * peak / maximum;
            else if (! (maximum > kSilence))
                std::fill (out.begin(), out.end(), 0.0f);
            return out;
        }

        /** Parse a comma- or space-separated list of numbers. Invalid tokens
            are skipped; the values keep their order. This is the editor's
            own reading of its two text fields.
        */
        inline std::vector<float> parseValues (const std::string& text)
        {
            std::vector<float> out;
            const char* p = text.c_str();
            while (*p != '\0')
            {
                while (*p != '\0'
                       && (*p == ',' || *p == ';' || *p == ' '
                           || *p == '\t' || *p == '\n' || *p == '\r'))
                    ++p;
                if (*p == '\0') break;

                char* end = nullptr;
                const float value = std::strtof (p, &end);
                if (end == p)
                {
                    // not a number: skip the token
                    while (*p != '\0' && *p != ',' && *p != ';'
                           && *p != ' ' && *p != '\t' && *p != '\n' && *p != '\r')
                        ++p;
                    continue;
                }
                if (std::isfinite (value)) out.push_back (value);
                p = end;
            }
            return out;
        }

        //================ the whole-wave commands ============================
        /** Scale the buffer to full scale. Silence (and an empty buffer) is
            left as it is; the return says whether a scaling happened.
        */
        inline bool normalize (std::vector<float>& samples)
        {
            float maximum = 0.0f;
            for (auto s : samples) maximum = std::max (maximum, std::abs (s));
            if (! (maximum > kSilence)) return false;
            for (auto& s : samples) s /= maximum;
            return true;
        }

        inline void invert (std::vector<float>& samples)
        {
            for (auto& s : samples) s = -s;
        }

        inline void reverse (std::vector<float>& samples)
        {
            std::reverse (samples.begin(), samples.end());
        }

        /** Subtract the mean, so the cycle has no DC offset. */
        inline void removeDc (std::vector<float>& samples)
        {
            if (samples.empty()) return;
            double sum = 0.0;
            for (auto s : samples) sum += (double) s;
            const float mean = (float) (sum / (double) samples.size());
            for (auto& s : samples) s -= mean;
        }

        /** The wrap-around smoothing Source/Waveform.h's preset has always
            used: each sample becomes the weighted mean of itself and its two
            neighbours. It works on the buffer's own length, so a 4096-sample
            table is smoothed as one table.
        */
        inline void smooth (std::vector<float>& samples, int passes = 1)
        {
            const int n = (int) samples.size();
            if (n <= 1 || passes <= 0) return;
            for (int p = 0; p < passes; ++p)
            {
                const std::vector<float> c = samples;
                for (int i = 0; i < n; ++i)
                    samples[(size_t) i] =
                        (c[(size_t) ((i - 1 + n) % n)]
                         + c[(size_t) i] * 2.0f
                         + c[(size_t) ((i + 1) % n)]) * 0.25f;
            }
        }

        /** Apply a whole-wave command in place. Smooth is the editor's
            three-pass smooth, the same as its Smooth preset.
        */
        inline void applyWholeWave (std::vector<float>& samples, WholeWave op)
        {
            switch (op)
            {
                case WholeWave::Normalize: normalize (samples); break;
                case WholeWave::Invert:    invert (samples); break;
                case WholeWave::Reverse:   reverse (samples); break;
                case WholeWave::RemoveDc:  removeDc (samples); break;
                case WholeWave::Smooth:    smooth (samples, 3); break;
                case WholeWave::count:
                default: break;
            }
        }
    }
}
