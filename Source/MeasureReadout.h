#pragma once

//==============================================================================
// D6: the Measure tool's readout.
//
// The Measure tool takes two points in the score canvas and reports the
// interval between them: the time difference in seconds and milliseconds,
// the frequency difference in hertz, the frequency ratio as a reduced
// fraction, and the interval in semitones and cents. The pitch interval is
// measured from the ordered frequency pair: `ratio = f2 / f1`, `semitones =
// 12 * log2 (ratio)` and `cents = 1200 * log2 (ratio)`.
//
// The ratio's fraction is the closest simple fraction with a denominator of
// at most `kMaxRatioDenominator`; that keeps an equal-tempered fifth
// (2^(7/12) = 1.4983...) readable as 3/2 while an exact octave stays 2/1.
//
// This header is free of JUCE: the readout math and its text formatting are
// checkable without a window.
//==============================================================================

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <numeric>
#include <sstream>
#include <string>
#include <utility>

namespace upic
{
    namespace measure
    {
        inline constexpr int kMaxRatioDenominator = 64;

        /** The readout of two measured points. Time and frequency differences
            are magnitudes; the ratio, semitones and cents follow the ordered
            frequency pair (f2 / f1), so a descending interval is negative. */
        struct Readout
        {
            bool valid = false;
            double dtSeconds = 0.0;
            double dfHz = 0.0;
            double ratio = 0.0;
            long long ratioNumerator = 0;
            long long ratioDenominator = 1;
            double semitones = 0.0;
            double cents = 0.0;
            // D7: the geometry target the endpoint(s) snapped to, if any.
            std::string snappedTarget;
        };

        /** The closest rational approximation to `value` with a denominator
            no larger than `maxDen`. `value` must be positive and finite. */
        inline void approximateRatio (double value, long long& numerator,
                                      long long& denominator,
                                      int maxDen = kMaxRatioDenominator) noexcept
        {
            numerator = 0;
            denominator = 1;
            if (! std::isfinite (value) || value <= 0.0 || maxDen < 1)
                return;

            const bool inverted = value < 1.0;
            double x = inverted ? 1.0 / value : value;

            long long p0 = 0, q0 = 1;
            long long p1 = 1, q1 = 0;
            for (int i = 0; i < 48 && std::isfinite (x); ++i)
            {
                const double aD = std::floor (x);
                if (aD > 1.0e9) break;
                const long long a = (long long) aD;
                const long long p2 = a * p1 + p0;
                const long long q2 = a * q1 + q0;
                if (q2 > maxDen) break;
                p0 = p1; q0 = q1;
                p1 = p2; q1 = q2;
                const double remainder = x - aD;
                if (remainder < 1.0e-12) break;
                x = 1.0 / remainder;
            }

            if (p1 <= 0 || q1 <= 0)
            {
                numerator = 1;
                denominator = 1;
                return;
            }

            if (inverted)
                std::swap (p1, q1);
            const long long g = std::gcd (p1, q1);
            numerator = p1 / g;
            denominator = q1 / g;
        }

        /** The readout of the two points (t1, f1) and (t2, f2). */
        inline Readout compute (double t1, double f1, double t2, double f2) noexcept
        {
            Readout r;
            r.dtSeconds = (std::isfinite (t1) && std::isfinite (t2))
                              ? std::abs (t2 - t1) : 0.0;
            r.valid = std::isfinite (f1) && std::isfinite (f2) && f1 > 0.0 && f2 > 0.0;

            if (r.valid)
            {
                r.dfHz = std::abs (f2 - f1);
                r.ratio = f2 / f1;
                r.ratioNumerator = 0;
                r.ratioDenominator = 1;
                approximateRatio (r.ratio, r.ratioNumerator, r.ratioDenominator);
                r.semitones = 12.0 * std::log2 (r.ratio);
                r.cents = 1200.0 * std::log2 (r.ratio);
            }
            return r;
        }

        /** The overlay's one-line readout. */
        inline std::string formatReadout (const Readout& r)
        {
            std::ostringstream out;
            out << std::fixed;
            out << "dt " << std::setprecision (3) << r.dtSeconds << " s ("
                << std::setprecision (1) << r.dtSeconds * 1000.0 << " ms) | df ";
            if (r.valid)
            {
                out << std::setprecision (2) << r.dfHz << " Hz | ratio "
                    << r.ratioNumerator << "/" << r.ratioDenominator
                    << " | " << std::setprecision (2) << r.semitones << " st | "
                    << std::setprecision (2) << r.cents << " ct";
            }
            else
            {
                out << "n/a | ratio n/a | n/a st | n/a ct";
            }
            if (! r.snappedTarget.empty())
                out << " | snap: " << r.snappedTarget;
            return out.str();
        }
    }
}
