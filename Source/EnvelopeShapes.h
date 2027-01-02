#pragma once

//==============================================================================
// D17: the envelope editor's shape tools.
//
// The envelope editor edits one amplitude curve per envelope: a sorted list of
// points over the arc's life (x = 0..1) and its gain (y = 0..1). Its five
// presets live on Envelope (Source/Envelope.h); this helper is the arithmetic
// beside them: the generators, the exponential decay fit, the two mirrors and
// the whole-curve commands.
//
// The helper holds no widget and no document. It works on a plain point
// vector, so the model stays what it is:
//
//   - a generator replaces the point list with a clean curve;
//   - a whole-curve command rewrites the points it is given and keeps their
//     count (and the curve's ends where the command should);
//   - nothing leaves 0..1, and an empty or single-point curve is refused by
//     the commands that need two ends.
//
// The point type is the caller's: any element with public float members `x`
// and `y` that can be default-constructed will do, so the editor's own
// `upic::EnvPoint` needs no conversion and this file needs no JUCE.
//
// The decay curve is
//
//     y(u) = y0 + (y1 - y0) * (1 - exp(-k*u)) / (1 - exp(-k))
//
// with `u` the normalized time (0 at the first point, 1 at the last) and `k`
// the rate: k = 0 is the straight line, k > 0 falls away from y0, and a
// negative k gathers towards y1. The formula lands exactly on both ends for
// every k, so a fit never moves the curve's ends.
//==============================================================================

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

namespace upic
{
    namespace env_shapes
    {
        // The silent curve's guard: a peak at or below this is not scaled,
        // and a curve whose points all sit at zero stays at zero.
        constexpr float kSilence = 1.0e-6f;
        // A generator's point count: nine points read as a curve and stay
        // cheap to edit. The count is clamped to [2, 64].
        constexpr int kGeneratedPoints = 9;
        constexpr int kMaxGeneratedPoints = 64;
        // The rate below which the decay curve is the straight line.
        constexpr float kFlatRate = 1.0e-6f;

        //================ the generators ======================================
        enum class Generator : int
        {
            Decay = 0,   // exponential 1 -> 0
            Ramp,        // linear 1 -> 0
            Swell,       // exponential 0 -> 1
            count
        };

        inline const char* generatorName (Generator g) noexcept
        {
            switch (g)
            {
                case Generator::Decay: return "Decay";
                case Generator::Ramp:  return "Ramp";
                case Generator::Swell: return "Swell";
                case Generator::count:
                default:               return "";
            }
        }

        inline float clamp01 (float v) noexcept
        {
            return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v);
        }

        //================ the decay curve =====================================
        /** The decay curve's value at `u` (0..1), from `from` at u = 0 to
            `to` at u = 1. A rate of zero is the straight line; the ends are
            exact for every rate.
        */
        inline float curveAt (float u, float from, float to, float rate) noexcept
        {
            if (u <= 0.0f) return from;
            if (u >= 1.0f) return to;
            if (! (std::abs (rate) > kFlatRate))
                return from + (to - from) * u;

            const double k = (double) rate;
            const double denominator = 1.0 - std::exp (-k);
            if (! (std::abs (denominator) > 1.0e-12))
                return from + (to - from) * u;

            const double e = (1.0 - std::exp (-k * (double) u)) / denominator;
            return (float) ((double) from + ((double) to - (double) from) * e);
        }

        //================ the point helpers ===================================
        template <typename Point>
        inline void sortByTime (std::vector<Point>& points)
        {
            std::stable_sort (points.begin(), points.end(),
                              [] (const Point& a, const Point& b)
                              { return a.x < b.x; });
        }

        template <typename Point>
        inline bool insideUnitSquare (const std::vector<Point>& points)
        {
            for (const auto& p : points)
                if (p.x < -1.0e-6f || p.x > 1.0f + 1.0e-6f
                    || p.y < -1.0e-6f || p.y > 1.0f + 1.0e-6f)
                    return false;
            return true;
        }

        //================ the generators ======================================
        /** A generated curve: `count` points from the first end to the last,
            evenly spaced in time. The point type is the caller's.
        */
        template <typename Point>
        inline std::vector<Point> generate (Generator g, int count,
                                           float rate = 4.0f)
        {
            count = count < 2 ? 2 : (count > kMaxGeneratedPoints
                                         ? kMaxGeneratedPoints : count);

            std::vector<Point> out ((size_t) count);
            for (int i = 0; i < count; ++i)
            {
                const float u = (float) i / (float) (count - 1);
                Point p {};
                p.x = u;
                switch (g)
                {
                    case Generator::Decay:
                        p.y = curveAt (u, 1.0f, 0.0f, rate);
                        break;
                    case Generator::Ramp:
                        p.y = 1.0f - u;
                        break;
                    case Generator::Swell:
                        p.y = curveAt (u, 0.0f, 1.0f, rate);
                        break;
                    case Generator::count:
                    default:
                        p.y = 1.0f;
                        break;
                }
                p.y = clamp01 (p.y);
                out[(size_t) i] = p;
            }
            return out;
        }

        //================ the exponential fit =================================
        /** Rewrite every interior point's gain onto the decay curve between
            the curve's own ends. The ends do not move and the times do not
            move. A curve with fewer than two points, or with no time span,
            is left as it is and the return is false.
        */
        template <typename Point>
        inline bool fitDecay (std::vector<Point>& points, float rate = 4.0f)
        {
            if (points.size() < 2) return false;
            sortByTime (points);

            const float x0 = points.front().x;
            const float x1 = points.back().x;
            if (! (x1 - x0 > 1.0e-9f)) return false;

            const float y0 = points.front().y;
            const float y1 = points.back().y;
            for (size_t i = 1; i + 1 < points.size(); ++i)
            {
                const float u = (points[i].x - x0) / (x1 - x0);
                points[i].y = clamp01 (curveAt (u, y0, y1, rate));
            }
            return true;
        }

        //================ the mirrors =========================================
        /** Mirror the curve in time: every point's time is reflected about
            the middle of the envelope. The curve plays backwards. An empty
            curve is refused.
        */
        template <typename Point>
        inline bool mirrorTime (std::vector<Point>& points)
        {
            if (points.empty()) return false;
            for (auto& p : points)
                p.x = clamp01 (1.0f - p.x);
            sortByTime (points);
            return true;
        }

        /** Mirror the curve in amplitude: every gain is reflected about the
            half-gain line. A swell becomes a decay, and back. An empty curve
            is refused.
        */
        template <typename Point>
        inline bool mirrorAmp (std::vector<Point>& points)
        {
            if (points.empty()) return false;
            for (auto& p : points)
                p.y = clamp01 (1.0f - p.y);
            return true;
        }

        //================ the whole-curve commands ============================
        /** Scale the curve so its peak sits at `peak` (full scale by
            default). A silent curve is left as it is and the return says no
            scaling happened; there is no division by zero.
        */
        template <typename Point>
        inline bool normalize (std::vector<Point>& points, float peak = 1.0f)
        {
            float maximum = 0.0f;
            for (const auto& p : points)
                maximum = std::max (maximum, std::abs (p.y));
            if (! (maximum > kSilence) || ! (peak > 0.0f)) return false;

            const float scale = peak / maximum;
            for (auto& p : points)
                p.y = clamp01 (p.y * scale);
            return true;
        }

        /** Smooth the curve: every interior point becomes the weighted mean
            of itself and its two neighbours. The two ends do not move, and
            the times do not move. A curve with fewer than three points is
            left as it is and the return is false.
        */
        template <typename Point>
        inline bool smooth (std::vector<Point>& points, int passes = 1)
        {
            const int n = (int) points.size();
            if (n < 3 || passes <= 0) return false;

            for (int pass = 0; pass < passes; ++pass)
            {
                const std::vector<Point> before = points;
                for (int i = 1; i + 1 < n; ++i)
                    points[(size_t) i].y =
                        clamp01 ((before[(size_t) (i - 1)].y
                                  + before[(size_t) i].y * 2.0f
                                  + before[(size_t) (i + 1)].y) * 0.25f);
            }
            return true;
        }

        /** Scale the curve in time about its start: a factor below one ends
            the curve earlier, a factor above one later. Times clamp to 0..1,
            and the points stay sorted.
        */
        template <typename Point>
        inline bool scaleTime (std::vector<Point>& points, float factor)
        {
            if (points.empty() || ! (factor > 0.0f)) return false;
            for (auto& p : points)
                p.x = clamp01 (p.x * factor);
            sortByTime (points);
            return true;
        }

        /** Scale the curve in amplitude about zero. Gains clamp to 0..1, so
            a curve that would go past full scale is held there.
        */
        template <typename Point>
        inline bool scaleAmp (std::vector<Point>& points, float factor)
        {
            if (points.empty() || ! (factor >= 0.0f)) return false;
            for (auto& p : points)
                p.y = clamp01 (p.y * factor);
            return true;
        }
    }
}
