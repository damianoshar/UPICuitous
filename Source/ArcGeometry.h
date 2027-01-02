#pragma once

//==============================================================================
// R2.3: the arc's geometry.
//
// The UPIC's page was a surface: a drawing could be turned, mirrored,
// aligned, stretched and repeated on it. Those operations are geometry,
// not data - they move a curve in the page's own normalised space, and
// they do not know what an arc is made of.
//
// The review's R012 asks for the arc's data and its geometry to be
// separate. The data stays in Source/Arc.h (the points, the material, the
// settings, the four classical transformations, the interpolation the
// engine reads per sample); the geometry moves here.
//
// The module is pure: no JUCE header, no GUI, no app header beyond the arc
// it moves. The page's own numbers - the units, the validation and the
// lookups - are the domain's, and the gate checks the boundary.
#include "ExactValue.h"
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <vector>

#include "Arc.h"
#include "PieceLimits.h"
#include "UpicConstants.h"
#include "UpicMath.h"

namespace upic
{
    //================ WP8: the geometric transforms =================
    //
    // The UPIC's page was a surface: a drawing could be turned, mirrored,
    // aligned, stretched and repeated on it. These helpers do that to the
    // DRAWN curve, in the page's own NORMALISED space:
    //
    //   x = t / duration                                  (the time)
    //   y = (log2 f - log2 lo) / (log2 hi - log2 lo)       (the pitch, in
    //                                                     octaves of the page's ambitus)
    //
    // In that space a rotation or a scale does not depend on the zoom, and a
    // rotation keeps the length of the curve.
    struct ArcFrame
    {
        double duration = 30.0;
        double pitchLo  = kDefaultPitchLo;
        double pitchHi  = kDefaultPitchHi;

        double logLo()   const { return std::log2 (std::max (1.0, pitchLo)); }
        double logHi()   const { return std::log2 (std::max (1.0, pitchHi)); }
        double logSpan() const { return std::max (1.0e-6, logHi() - logLo()); }

        double normX (double t) const { return duration > 1.0e-9 ? t / duration : 0.0; }
        double normY (double f) const { return (std::log2 (std::max (1.0, f)) - logLo()) / logSpan(); }
        double denormX (double x) const { return x * duration; }
        double denormY (double y) const { return std::exp2 (logLo() + y * logSpan()); }
    };

    // The arcs a transform touches. The app builds the scope (the selection,
    // a group or the whole page); the helpers only need the arcs.
    using ArcRefs = std::vector<Arc*>;

    // The bounding box of a scope, in normalised space. `valid` is false when
    // the scope has no points at all.
    struct ArcBounds
    {
        bool valid = false;
        double x0 = 0.0, x1 = 0.0, y0 = 0.0, y1 = 0.0;
        double centreX() const { return (x0 + x1) * 0.5; }
        double centreY() const { return (y0 + y1) * 0.5; }
    };

    inline ArcBounds arcBounds (const ArcRefs& arcs, const ArcFrame& frame)
    {
        ArcBounds b;
        for (const auto* a : arcs)
        {
            if (a == nullptr) continue;
            for (const auto& p : a->points)
            {
                const double x = frame.normX (p.t), y = frame.normY (p.freq);
                if (! b.valid)
                {
                    b.x0 = b.x1 = x; b.y0 = b.y1 = y; b.valid = true;
                    continue;
                }
                b.x0 = std::min (b.x0, x); b.x1 = std::max (b.x1, x);
                b.y0 = std::min (b.y0, y); b.y1 = std::max (b.y1, y);
            }
        }
        return b;
    }

    // The pitch centre of an arc: the geometric mean of its pitches (the
    // canvas is log-pitch, so this is the middle of the arc's own range).
    inline double arcPitchCentre (const Arc& a)
    {
        if (a.points.empty()) return 0.0;
        double sumLog = 0.0;
        for (const auto& p : a.points) sumLog += std::log2 (std::max (1.0, p.freq));
        return std::pow (2.0, sumLog / (double) a.points.size());
    }

    // Writes a transformed point back: the time stays on the page, the pitch
    // stays in the model's range, and a value that is not finite leaves the
    // point as it was (a NaN must not travel into the engine).
    inline void writeTransformedPoint (ArcPoint& p, double t, double f, const ArcFrame& frame)
    {
        if (std::isfinite (t))
            p.t = limits::clampFinite (t, 0.0, std::max (0.0, frame.duration));
        if (std::isfinite (f))
            p.freq = limits::clampFinite (f, kMinFreq, kMaxFreq);
    }

    // The engine's segment search reads the points in time order, so a
    // transform that reorders them (a rotation or a mirror can) has to sort
    // them again. The sort is stable: a staircase's two corners share a time
    // and their order is the direction of the jump.
    inline void sortTransformedPoints (Arc& a)
    {
        std::stable_sort (a.points.begin(), a.points.end(),
                          [] (const ArcPoint& x, const ArcPoint& y) { return x.t < y.t; });
    }

    // The rotation: the points turn about the anchor (normalised space). The
    // angle is in radians, anticlockwise (the page's y axis points up, so the
    // mathematical convention is the musical one).
    inline void transformRotate (const ArcRefs& arcs, const ArcFrame& frame,
                                 double anchorX, double anchorY, double angle)
    {
        if (! std::isfinite (angle) || upic::exactlyEqual (angle, 0.0)) return;
        const double c = std::cos (angle), s = std::sin (angle);
        for (auto* a : arcs)
        {
            if (a == nullptr) continue;
            for (auto& p : a->points)
            {
                const double x = frame.normX (p.t) - anchorX;
                const double y = frame.normY (p.freq) - anchorY;
                const double nx = anchorX + x * c - y * s;
                const double ny = anchorY + x * s + y * c;
                writeTransformedPoint (p, frame.denormX (nx), frame.denormY (ny), frame);
            }
            sortTransformedPoints (*a);
        }
    }

    // The two mirrors. They are their own inverse: mirroring twice gives the
    // curve back, as long as nothing was clamped on the way.
    inline void transformMirrorTime (const ArcRefs& arcs, const ArcFrame& frame, double axisX)
    {
        if (! std::isfinite (axisX)) return;
        for (auto* a : arcs)
        {
            if (a == nullptr) continue;
            for (auto& p : a->points)
            {
                const double x = frame.normX (p.t);
                writeTransformedPoint (p, frame.denormX (2.0 * axisX - x), p.freq, frame);
            }
            sortTransformedPoints (*a);
        }
    }

    inline void transformMirrorPitch (const ArcRefs& arcs, const ArcFrame& frame, double axisY)
    {
        if (! std::isfinite (axisY)) return;
        for (auto* a : arcs)
        {
            if (a == nullptr) continue;
            for (auto& p : a->points)
            {
                const double y = frame.normY (p.freq);
                writeTransformedPoint (p, p.t, frame.denormY (2.0 * axisY - y), frame);
            }
        }
    }

    // The scale. sx is the time scale, sy the pitch scale - and the pitch
    // scale works in the log domain, so sy = 2 doubles the distance between
    // the pitches (in octaves of the page's ambitus).
    inline void transformScale (const ArcRefs& arcs, const ArcFrame& frame,
                                double anchorX, double anchorY, double sx, double sy)
    {
        if (! (sx > 0.0) || ! (sy > 0.0)) return;
        if (! std::isfinite (sx) || ! std::isfinite (sy)) return;
        for (auto* a : arcs)
        {
            if (a == nullptr) continue;
            for (auto& p : a->points)
            {
                const double x = frame.normX (p.t), y = frame.normY (p.freq);
                const double nx = anchorX + (x - anchorX) * sx;
                const double ny = anchorY + (y - anchorY) * sy;
                writeTransformedPoint (p, frame.denormX (nx), frame.denormY (ny), frame);
            }
            sortTransformedPoints (*a);
        }
    }

    // The alignment: the arcs of the scope share an edge.
    //   0 = the starts (they all begin at the same time)
    //   1 = the ends   (they all end at the same time)
    //   2 = the pitch  (their pitch centres are the same)
    inline void transformAlign (const ArcRefs& arcs, const ArcFrame& frame, int edge)
    {
        if (arcs.empty()) return;

        if (edge == 0 || edge == 1)
        {
            double target = edge == 0 ? std::numeric_limits<double>::max()
                                      : -std::numeric_limits<double>::max();
            bool any = false;
            for (const auto* a : arcs)
            {
                if (a == nullptr || a->points.empty()) continue;
                const double t = edge == 0 ? a->startTime() : a->endTime();
                target = edge == 0 ? std::min (target, t) : std::max (target, t);
                any = true;
            }
            if (! any) return;

            for (auto* a : arcs)
            {
                if (a == nullptr || a->points.empty()) continue;
                const double t = edge == 0 ? a->startTime() : a->endTime();
                const double dt = target - t;
                for (auto& p : a->points) writeTransformedPoint (p, p.t + dt, p.freq, frame);
                sortTransformedPoints (*a);
            }
            return;
        }

        if (edge == 2)
        {
            double sumLog = 0.0;
            size_t count = 0;
            for (const auto* a : arcs)
            {
                if (a == nullptr) continue;
                for (const auto& p : a->points)
                {
                    sumLog += std::log2 (std::max (1.0, p.freq));
                    ++count;
                }
            }
            if (count == 0) return;
            const double target = std::pow (2.0, sumLog / (double) count);
            for (auto* a : arcs)
            {
                if (a == nullptr || a->points.empty()) continue;
                const double centre = arcPitchCentre (*a);
                if (! (centre > 0.0)) continue;
                const double factor = target / centre;
                for (auto& p : a->points)
                    writeTransformedPoint (p, p.t, p.freq * factor, frame);
            }
        }
    }

    // The repeat: copies of the scope, each one further along in time and in
    // pitch. A copy keeps everything the original had (its material, its
    // envelope, its own settings) and gets an id of its own; the caller adds
    // the copies to the page and moves the id counter past them.
    inline std::vector<Arc> transformRepeat (const ArcRefs& arcs, const ArcFrame& frame,
                                             double dt, double dPitch, int copies, int firstId)
    {
        std::vector<Arc> out;
        if (copies <= 0 || arcs.empty()) return out;
        if (! std::isfinite (dt) || ! std::isfinite (dPitch)) return out;
        const double pitchFactor = std::pow (2.0, dPitch / 12.0);
        int nextId = firstId;
        for (int k = 1; k <= copies; ++k)
        {
            const double timeOffset = dt * (double) k;
            const double pf = std::pow (pitchFactor, (double) k);
            for (const auto* a : arcs)
            {
                if (a == nullptr) continue;
                Arc copy = *a;
                copy.id = nextId++;
                for (auto& p : copy.points)
                    writeTransformedPoint (p, p.t + timeOffset, p.freq * pf, frame);
                sortTransformedPoints (copy);
                out.push_back (std::move (copy));
            }
        }
        return out;
    }

    constexpr int minHarmonic = 2;
    constexpr int maxHarmonic = 16;

    struct HarmonicSeries
    {
        std::vector<Arc> arcs;
        bool clamped = false;
    };

    // The caller reserves a contiguous ID range before creating copies.
    // The fundamental, when requested, is a copy like the other partials.
    inline HarmonicSeries generateHarmonicSeries (const Arc& source, const ArcFrame& frame,
                                                  int highest, bool includeFundamental, int firstId)
    {
        HarmonicSeries result;
        const int first = includeFundamental ? 1 : minHarmonic;
        if (highest < minHarmonic || highest > maxHarmonic || source.points.empty()
            || firstId < 1 || firstId > limits::kMaxItemId - (highest - first)) return result;

        result.arcs.reserve ((size_t) (highest - first + 1));
        for (int harmonic = first; harmonic <= highest; ++harmonic)
        {
            auto copy = source;
            copy.id = firstId + harmonic - first;
            for (auto& point : copy.points)
            {
                const double pitch = point.freq * (double) harmonic;
                point.freq = std::clamp (pitch, frame.pitchLo, frame.pitchHi);
                result.clamped = result.clamped || ! upic::exactlyEqual (pitch, point.freq);
            }
            result.arcs.push_back (std::move (copy));
        }
        return result;
    }

    namespace arc_layout
    {
        inline void include (ArcBounds& bounds, const ArcPoint& point, const ArcFrame& frame)
        {
            const double x = frame.normX (point.t), y = frame.normY (point.freq);
            if (! bounds.valid)
                bounds = { true, x, x, y, y };
            else
            {
                bounds.x0 = std::min (bounds.x0, x);
                bounds.x1 = std::max (bounds.x1, x);
                bounds.y0 = std::min (bounds.y0, y);
                bounds.y1 = std::max (bounds.y1, y);
            }
        }

        // If a legacy curve already extends outside the ambitus, leave
        // zero available so pressing a handle never changes its geometry.
        inline double limitShift (double shift, double first, double last)
        {
            return std::clamp (shift, std::min (0.0, -first), std::max (0.0, 1.0 - last));
        }

        inline double limitScale (double first, double last, double anchor)
        {
            double maximum = std::numeric_limits<double>::infinity();
            if (first < anchor) maximum = std::min (maximum, anchor / (anchor - first));
            if (last > anchor) maximum = std::min (maximum, (1.0 - anchor) / (last - anchor));
            return std::max (1.0, maximum);
        }

        struct Transform
        {
            double anchorX = 0.0, anchorY = 0.0;
            double scaleX = 1.0, scaleY = 1.0;
            double shiftX = 0.0, shiftY = 0.0;

            ArcPoint apply (ArcPoint point, const ArcFrame& frame) const
            {
                const double x = frame.normX (point.t), y = frame.normY (point.freq);
                const double nextX = x + (x - anchorX) * (scaleX - 1.0) + shiftX;
                const double nextY = y + (y - anchorY) * (scaleY - 1.0) + shiftY;
                if (! upic::exactlyEqual (nextX, x)) point.t = frame.denormX (std::clamp (nextX, 0.0, 1.0));
                if (! upic::exactlyEqual (nextY, y)) point.freq = frame.denormY (std::clamp (nextY, 0.0, 1.0));
                return point;
            }
        };

        // Directions use time and pitch coordinates: right and up are positive.
        inline Transform selectionTransform (const ArcBounds& bounds, int xDirection, int yDirection,
                                             double dx, double dy, bool keepAspect, bool move)
        {
            Transform result;
            if (move)
            {
                result.shiftX = limitShift (dx, bounds.x0, bounds.x1);
                result.shiftY = limitShift (dy, bounds.y0, bounds.y1);
                return result;
            }

            result.anchorX = xDirection == 0 ? bounds.centreX() : xDirection > 0 ? bounds.x0 : bounds.x1;
            result.anchorY = yDirection == 0 ? bounds.centreY() : yDirection > 0 ? bounds.y0 : bounds.y1;
            const double width = bounds.x1 - bounds.x0, height = bounds.y1 - bounds.y0;
            const double sx = width > 1e-9 ? xDirection * dx / width : 0.0;
            const double sy = height > 1e-9 ? yDirection * dy / height : 0.0;
            const double maxX = limitScale (bounds.x0, bounds.x1, result.anchorX);
            const double maxY = limitScale (bounds.y0, bounds.y1, result.anchorY);
            if (keepAspect)
            {
                const double change = std::abs (sx) >= std::abs (sy) ? sx : sy;
                result.scaleX = result.scaleY = std::clamp (1.0 + change, 0.0, std::min (maxX, maxY));
            }
            else
            {
                result.scaleX = std::clamp (1.0 + sx, 0.0, maxX);
                result.scaleY = std::clamp (1.0 + sy, 0.0, maxY);
            }
            return result;
        }

        enum class Command { playhead = 20, grid, earliest, distribute, quantise, array };

        struct Timing { double start, end; };

        inline double boundedStart (Timing arc, double target, double duration)
        {
            return std::clamp (target, 0.0, std::max (0.0, duration - (arc.end - arc.start)));
        }

        inline std::vector<double> starts (const std::vector<Timing>& arcs, Command command,
                                           double duration, double playhead, double grid)
        {
            if (arcs.empty()) return {};
            std::vector<size_t> order;
            order.reserve (arcs.size());
            for (size_t i = 0; i < arcs.size(); ++i) order.push_back (i);
            std::stable_sort (order.begin(), order.end(), [&] (size_t a, size_t b) { return arcs[a].start < arcs[b].start; });
            const double first = arcs[order.front()].start;
            const auto snap = [grid] (double time, double latest)
            {
                return std::clamp (std::round (time * grid), 0.0, std::floor (latest * grid + 1e-12)) / grid;
            };
            std::vector<double> result;
            result.reserve (arcs.size());
            for (auto arc : arcs) result.push_back (arc.start);
            if ((command == Command::grid || command == Command::quantise) && grid <= 0.0) return result;
            if (command == Command::distribute)
            {
                if (arcs.size() < 3) return result;
                // Keep starts equally spaced even when a longer arc would
                // run over the page edge at the requested spacing.
                double step = (arcs[order.back()].start - first) / (double) (arcs.size() - 1);
                for (size_t i = 1; i < order.size(); ++i)
                    step = std::min (step, std::max (0.0, boundedStart (arcs[order[i]], duration, duration) - first) / (double) i);
                for (size_t i = 0; i < order.size(); ++i)
                    result[order[i]] = boundedStart (arcs[order[i]], first + (double) i * step, duration);
                return result;
            }

            if (command == Command::quantise)
            {
                for (size_t i = 0; i < arcs.size(); ++i)
                    result[i] = snap (arcs[i].start, boundedStart (arcs[i], duration, duration));
                return result;
            }

            double latest = duration;
            for (auto arc : arcs) latest = boundedStart (arc, latest, duration);
            const double target = command == Command::grid ? snap (first, latest)
                : std::clamp (command == Command::playhead ? playhead : first, 0.0, latest);
            std::fill (result.begin(), result.end(), target);
            return result;
        }

        inline Arc arrayCopy (const Arc& source, const ArcFrame& frame, int id,
                              double seconds, double semitones)
        {
            Arc copy = source;
            copy.id = id;
            const double dt = boundedStart ({ source.startTime(), source.endTime() },
                                            source.startTime() + seconds, frame.duration) - source.startTime();
            for (auto& point : copy.points)
            {
                point.t = std::clamp (point.t + dt, 0.0, frame.duration);
                if (! upic::exactlyEqual (semitones, 0.0))
                    point.freq = std::exp2 (std::clamp (std::log2 (point.freq) + semitones / 12.0,
                                                         frame.logLo(), frame.logHi()));
            }
            return copy;
        }
    }
}
