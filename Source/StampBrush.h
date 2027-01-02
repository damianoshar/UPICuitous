#pragma once

//==============================================================================
// D5: the stamp and repeat brush.
//
// The stamp source is an existing arc (the first selected arc, else the last
// arc touched). A copy is the source arc's material fields with its points
// shifted in time so the source's first point sits at the pointer time and
// transposed in log2 pitch so the source's first point maps to the pointer's
// pitch, preserving the internal contour. Time is clamped to the page and
// frequency to the model's allowed range.
//
// The options are view preferences (session state), never part of the piece.
// Spacing is either a time interval in seconds or a count of time-grid steps
// (one grid step is 1 / timeGrid seconds; with the grid off the seconds value
// is the fallback). This header is free of JUCE: the copy math, the spacing
// resolution and the copy budget are checkable without a window.
//==============================================================================

#include <algorithm>
#include <cmath>
#include <vector>

#include "Arc.h"
#include "PieceLimits.h"
#include "UpicConstants.h"

namespace upic
{
    namespace stamp
    {
        enum class SpacingMode : int
        {
            Seconds = 0,
            GridSteps,
            count
        };

        inline const char* spacingModeName (SpacingMode m) noexcept
        {
            switch (m)
            {
                case SpacingMode::Seconds:   return "Seconds";
                case SpacingMode::GridSteps: return "Grid steps";
                case SpacingMode::count:
                default:                     return "Seconds";
            }
        }

        inline constexpr double kMinSpacingSeconds = 0.05;
        inline constexpr double kMaxSpacingSeconds = 10.0;
        inline constexpr int    kMinSpacingSteps   = 1;
        inline constexpr int    kMaxSpacingSteps   = 64;
        inline constexpr int    kMinMaxCopies      = 1;
        inline constexpr int    kMaxMaxCopies      = 256;

        /** The stamp and repeat brush options. */
        struct StampSettings
        {
            SpacingMode spacingMode = SpacingMode::Seconds;
            double spacingSeconds = 0.5;  // the value used in Seconds mode
            int spacingSteps = 1;         // the value used in Grid steps mode
            bool followPitch = false;     // each copy follows the pointer's pitch
            int maxCopies = 64;           // copies per stamp gesture
        };

        inline StampSettings normalise (StampSettings s) noexcept
        {
            s.spacingMode = (SpacingMode) std::clamp (
                (int) s.spacingMode, 0, (int) SpacingMode::count - 1);
            if (! std::isfinite (s.spacingSeconds))
                s.spacingSeconds = 0.5;
            s.spacingSeconds = std::clamp (s.spacingSeconds,
                                           kMinSpacingSeconds, kMaxSpacingSeconds);
            s.spacingSteps = std::clamp (s.spacingSteps,
                                         kMinSpacingSteps, kMaxSpacingSteps);
            s.maxCopies = std::clamp (s.maxCopies,
                                      kMinMaxCopies, kMaxMaxCopies);
            return s;
        }

        /** The spacing between copies in seconds. Grid steps use the time
            grid's step length; with the grid off the seconds value is the
            fallback so the brush still has a usable spacing. */
        inline double resolveSpacingSeconds (const StampSettings& settings,
                                             double timeGrid) noexcept
        {
            const auto s = normalise (settings);
            if (s.spacingMode == SpacingMode::GridSteps && timeGrid > 0.0)
                return (double) s.spacingSteps / timeGrid;
            return s.spacingSeconds;
        }

        inline int copiesRemaining (const StampSettings& settings,
                                    int copiesSoFar, int pageArcCount) noexcept
        {
            const auto s = normalise (settings);
            const int bySettings = std::max (0, s.maxCopies - std::max (0, copiesSoFar));
            const int byPage = std::max (0, limits::kMaxArcsPerPage - std::max (0, pageArcCount));
            return std::min (bySettings, byPage);
        }

        inline bool hasRoomForCopy (const StampSettings& settings,
                                    int copiesSoFar, int pageArcCount) noexcept
        {
            return copiesRemaining (settings, copiesSoFar, pageArcCount) > 0;
        }

        /** Has the pointer travelled far enough in time for the next copy? */
        inline bool spacingReached (double lastPlacedTime, double pointerTime,
                                    double spacingSeconds) noexcept
        {
            if (! (spacingSeconds > 0.0)) return false;
            return std::abs (pointerTime - lastPlacedTime) + 1.0e-9 >= spacingSeconds;
        }

        inline double clampFreq (double f) noexcept
        {
            return std::clamp (f, kMinFreq, kMaxFreq);
        }

        inline double clampTime (double t, double durationSec) noexcept
        {
            return std::clamp (t, 0.0, std::max (0.0, durationSec));
        }

        /** One stamp copy: the source points shifted in time so the first
            point lands at `pointerTime` and scaled in frequency so its first
            point's pitch lands at `pointerFreq` (the transposition preserves
            the internal contour until a point clamps). The points keep their
            order sorted stably by time. */
        inline std::vector<ArcPoint> copyPoints (const std::vector<ArcPoint>& source,
                                                 double pointerTime,
                                                 double pointerFreq,
                                                 double durationSec)
        {
            std::vector<ArcPoint> out;
            if (source.empty()) return out;

            const double dur = std::max (0.0, durationSec);
            const double dt = pointerTime - source.front().t;
            const double first = clampFreq (source.front().freq);
            const double ratio = clampFreq (pointerFreq) / first;

            out.reserve (source.size());
            for (const auto& p : source)
            {
                ArcPoint q;
                q.t = clampTime (p.t + dt, dur);
                q.freq = clampFreq (p.freq * ratio);
                q.i = p.i;
                out.push_back (q);
            }
            std::stable_sort (out.begin(), out.end(),
                              [] (const ArcPoint& a, const ArcPoint& b) { return a.t < b.t; });
            return out;
        }
    }
}
