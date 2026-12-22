#pragma once

//==============================================================================
// D7: geometry magnets.
//
// The drawing tools can snap to the geometry already on the page instead of
// (or before) the coarse grid: arc points and endpoints, segment
// intersections, user guides, the playhead, zone borders and the page edges.
//
// The helper is free of JUCE and of the document: the caller feeds it the
// candidate targets in page space (time in seconds, frequency in hertz) and
// the pointer, and gets back the nearest target inside the screen-space
// radius plus its kind. The screen distance is converted through the mapper's
// scale, so the radius stays the same number of pixels at every zoom.
//
// Priority order (lower rank wins; a target of a higher-priority kind in
// range beats a nearer target of a lower-priority kind, so the geometry wins
// over the coarse time grid and over the page edges):
//
//   1. arcEndpoint  - the first or last point of an arc
//   2. arcPoint     - an interior point of an arc
//   3. intersection - a crossing of two segments (optional to generate)
//   4. guide        - a user guide line
//   5. playhead     - the transport's playhead (a vertical line)
//   6. zoneBorder   - the left or right border of a sieve zone (vertical)
//   7. pageEdge     - the page's time or pitch edges
//
// Within one kind the nearest target wins (ties keep the earlier target).
// A line target fixes only its own axis: a vertical line snaps time and
// leaves the pitch alone, a horizontal line snaps pitch and leaves the time
// alone. Stickiness still applies to the snapped result: `blend()` moves the
// pointer toward the target by the stickiness, 0 = free and 1 = exact.
//==============================================================================

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace upic
{
    namespace geom_snap
    {
        enum class Kind
        {
            none = 0,
            arcEndpoint,
            arcPoint,
            intersection,
            guide,
            playhead,
            zoneBorder,
            pageEdge
        };

        /** The short tag shown by the snap marker and the Measure readout. */
        inline const char* kindName (Kind kind) noexcept
        {
            switch (kind)
            {
                case Kind::arcEndpoint:  return "arc endpoint";
                case Kind::arcPoint:     return "arc point";
                case Kind::intersection: return "intersection";
                case Kind::guide:        return "guide";
                case Kind::playhead:     return "playhead";
                case Kind::zoneBorder:   return "zone border";
                case Kind::pageEdge:     return "page edge";
                case Kind::none:
                default:                 return "none";
            }
        }

        /** The priority rank: lower wins. Documented in the header comment. */
        inline int priorityOf (Kind kind) noexcept
        {
            switch (kind)
            {
                case Kind::arcEndpoint:  return 1;
                case Kind::arcPoint:     return 2;
                case Kind::intersection: return 3;
                case Kind::guide:        return 4;
                case Kind::playhead:     return 5;
                case Kind::zoneBorder:   return 6;
                case Kind::pageEdge:     return 7;
                case Kind::none:
                default:                 return 100;
            }
        }

        /** A candidate target in page space. `line` marks an infinite
            axis-aligned line: `vertical` means time is fixed at `t` and the
            frequency is free, otherwise the pitch is fixed at `f`. */
        struct Target
        {
            Kind kind = Kind::none;
            double t = 0.0;
            double f = 0.0;
            bool line = false;
            bool vertical = true;

            static Target point (Kind k, double time, double freq) noexcept
            {
                Target x;
                x.kind = k;
                x.t = time;
                x.f = freq;
                return x;
            }
            static Target verticalLine (Kind k, double time) noexcept
            {
                Target x;
                x.kind = k;
                x.t = time;
                x.line = true;
                x.vertical = true;
                return x;
            }
            static Target horizontalLine (Kind k, double freq) noexcept
            {
                Target x;
                x.kind = k;
                x.f = freq;
                x.line = true;
                x.vertical = false;
                return x;
            }
        };

        inline constexpr double kDefaultRadiusPx = 8.0;

        /** The mapper's scales and the snap radius in screen pixels. */
        struct Scale
        {
            double pxPerSec = 1.0;
            double pxPerLog2 = 1.0;
            double radiusPx = kDefaultRadiusPx;
        };

        struct Result
        {
            bool snapped = false;
            Target target;
            double distancePx = 0.0;
        };

        inline double safeLog2Freq (double f) noexcept
        {
            return std::log2 (std::max (1.0, f));
        }

        /** The screen-space distance from the pointer (t, f) to a target. */
        inline double distancePx (const Target& target, double t, double f,
                                  const Scale& scale) noexcept
        {
            const double pxPerSec = (std::isfinite (scale.pxPerSec) && scale.pxPerSec > 0.0)
                                        ? scale.pxPerSec : 1.0;
            const double pxPerLog2 = (std::isfinite (scale.pxPerLog2) && scale.pxPerLog2 > 0.0)
                                         ? scale.pxPerLog2 : 1.0;
            const double dx = (t - target.t) * pxPerSec;
            const double dy = (safeLog2Freq (f) - safeLog2Freq (target.f)) * pxPerLog2;
            if (target.line)
                return target.vertical ? std::abs (dx) : std::abs (dy);
            return std::sqrt (dx * dx + dy * dy);
        }

        /** The nearest target within the scale's radius. Among the kinds in
            range, the highest-priority kind wins; within a kind the nearest
            target wins. */
        inline Result snap (const Target* targets, std::size_t count,
                            double t, double f, const Scale& scale) noexcept
        {
            Result best;
            if (targets == nullptr || ! std::isfinite (t) || ! std::isfinite (f))
                return best;

            const double radius = (std::isfinite (scale.radiusPx) && scale.radiusPx >= 0.0)
                                      ? scale.radiusPx : 0.0;
            int bestPriority = 1000;

            for (std::size_t i = 0; i < count; ++i)
            {
                const Target& cand = targets[i];
                if (cand.kind == Kind::none)
                    continue;
                if (cand.line && ! (std::isfinite (cand.t) && std::isfinite (cand.f)))
                    continue;
                if (! (std::isfinite (cand.t) && std::isfinite (cand.f)))
                    continue;
                const double d = distancePx (cand, t, f, scale);
                if (! std::isfinite (d) || d > radius)
                    continue;
                const int pr = priorityOf (cand.kind);
                if (! best.snapped || pr < bestPriority
                    || (pr == bestPriority && d < best.distancePx))
                {
                    best.snapped = true;
                    best.target = cand;
                    best.distancePx = d;
                    bestPriority = pr;
                }
            }
            return best;
        }

        /** Convenience overload for a vector-like container. */
        template <typename Container>
        inline Result snap (const Container& targets, double t, double f,
                            const Scale& scale) noexcept
        {
            return snap (targets.data(), targets.size(), t, f, scale);
        }

        /** Apply the stickiness (0 free .. 1 exact) to a snapped result. A
            line target moves only the axis it fixes. */
        inline void blend (const Result& result, double& t, double& f,
                           double stickiness) noexcept
        {
            if (! result.snapped)
                return;
            stickiness = std::clamp (stickiness, 0.0, 1.0);
            if (result.target.line)
            {
                if (result.target.vertical)
                    t = t + (result.target.t - t) * stickiness;
                else
                    f = f + (result.target.f - f) * stickiness;
                return;
            }
            t = t + (result.target.t - t) * stickiness;
            f = f + (result.target.f - f) * stickiness;
        }
    }
}
