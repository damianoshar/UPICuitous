#pragma once

//==============================================================================
// D2: the shape and curve samplers.
//
// The Shape tool draws analytic curves (a circular arc through three points,
// an ellipse from a bounding drag, a parabola through three points and an
// exponential glissando) and parametric curves (sine, triangle, saw, square
// and a seeded random walk). The tool decides which geometry the drag means;
// this header turns that geometry into points.
//
// It is free of JUCE: the geometry is in the page's own normalised space
// (x runs left to right, y runs top to bottom, both 0..1), and the points it
// returns are the model's ArcPoints. That keeps the samplers checkable
// without a window, and keeps the one commit path in ScoreEditor.cpp the
// only place that touches the page.
//
// The normalised y is the canvas's own picture space: it is linear in log2
// frequency, so a curve drawn on the screen is the curve that is committed.
// The circle, the ellipse and the parabola are sampled in that space so
// their on-screen shape is what the user drew. The exponential glissando and
// the generators are sampled in log2 frequency (the same space) - the
// exponential is therefore a straight line in log frequency, i.e. a
// constant number of octaves per second.
//==============================================================================

#include "ExactValue.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iterator>
#include <vector>

#include "Arc.h"
#include "PieceLimits.h"
#include "UpicConstants.h"
#include "UpicMath.h"

namespace upic
{
    namespace draw_shapes
    {
        //================ what the Shape tool can draw =======================
        enum class Kind : int
        {
            CircleArc = 0,   // three points on the circle
            Ellipse,         // a bounding drag; the upper (or lower) half
            Parabola,        // three points on a vertical parabola
            Exponential,     // a drag; constant octaves per second
            Sine,            // a bounding drag; cycles and phase
            Triangle,
            Saw,
            Square,
            RandomWalk,      // a bounding drag; seeded
            count
        };

        inline bool isGenerator (Kind k) noexcept
        {
            return k >= Kind::Sine && k <= Kind::RandomWalk;
        }

        inline bool isThreePoint (Kind k) noexcept
        {
            return k == Kind::CircleArc || k == Kind::Parabola;
        }

        inline const char* kindName (Kind k) noexcept
        {
            switch (k)
            {
                case Kind::CircleArc:  return "Circular arc";
                case Kind::Ellipse:    return "Ellipse";
                case Kind::Parabola:   return "Parabola";
                case Kind::Exponential:return "Exponential glissando";
                case Kind::Sine:       return "Sine";
                case Kind::Triangle:   return "Triangle";
                case Kind::Saw:        return "Saw";
                case Kind::Square:     return "Square";
                case Kind::RandomWalk: return "Random walk";
                case Kind::count:
                default:               return "Shape";
            }
        }

        /** The Shape tool's options. They are session state (the tool's
            preferences), never part of the piece. */
        struct ShapeSettings
        {
            Kind kind = Kind::CircleArc;
            double cycles = 3.0;     // sine/triangle/saw/square: 1..32
            double phase = 0.0;      // turns: 0..1
            int seed = 20261220;     // the random walk's seed
            double walkStep = 0.18;  // the walk's step, as a share of half the box
            int direction = 0;       // oscillators: <0 inverts; walk: 0 level, +1 up, -1 down
        };

        //================ page-space geometry ================================
        /** A point in the page's normalised picture space: x left-to-right,
            y top-to-bottom, both 0..1. */
        struct Point
        {
            double x = 0.0;
            double y = 0.0;
        };

        /** The mapping the caller's view gives the sampler. It is the
            coordinate mapper's own arithmetic: the time axis is linear and
            the pitch axis is logarithmic over the page's ambitus. */
        struct SampleOptions
        {
            double durationSec = 30.0;
            double pitchLo = kDefaultPitchLo;
            double pitchHi = kDefaultPitchHi;

            double timeZoom = 1.0, timeOffset = 0.0;
            double freqZoom = 1.0, freqOffset = 0.0;

            double minSpacingSec = 0.015;
            int maxPoints = limits::kMaxPointsPerArc;

            float plotWidthPx = 800.0f;
            float plotHeightPx = 400.0f;
        };

        /** The drag geometry. `hasC` is true for the three-point shapes. */
        struct Geometry
        {
            Point a, b, c;
            bool hasC = false;
        };

        inline double clamp01 (double v) noexcept
        {
            return std::clamp (v, 0.0, 1.0);
        }

        inline Point clampPoint (Point p) noexcept
        {
            return { clamp01 (p.x), clamp01 (p.y) };
        }

        //================ the adaptive sampler ===============================
        // The error is measured in screen pixels: the midpoint of a segment
        // must sit on the chord within `tolerance` (a third of a pixel by
        // default), or the segment is split. The cap is the piece format's
        // points-per-arc limit; a curve that reaches it stops splitting.
        template <typename Fn>
        inline std::vector<Point> sampleFunction (Fn&& fn, double x0, double x1,
                                                  const SampleOptions& opt,
                                                  double tolerance = 0.35)
        {
            std::vector<Point> out;
            if (! (std::abs (x1 - x0) > 1.0e-9)) return out;

            if (x1 < x0) std::swap (x0, x1);

            const int cap = std::max (2, opt.maxPoints);
            const double wpx = std::max (1.0f, opt.plotWidthPx);
            const double hpx = std::max (1.0f, opt.plotHeightPx);

            auto eval = [&fn] (double x) { return clampPoint (fn (x)); };

            const Point pa = eval (x0);
            const Point pb = eval (x1);
            out.push_back (pa);

            auto recurse = [&] (auto&& self, double xa, Point a,
                                double xb, Point b, int depth) -> void
            {
                if ((int) out.size() + 2 > cap)
                {
                    out.push_back (b);
                    return;
                }

                const double xm = (xa + xb) * 0.5;
                const Point m = eval (xm);

                const double dx = (xb - xa) * wpx;
                const double dy = (b.y - a.y) * hpx;
                const double px = (xm - xa) * wpx;
                const double py = (m.y - a.y) * hpx;

                double error = 0.0;
                const double len2 = dx * dx + dy * dy;
                if (len2 < 1.0e-12)
                    error = std::sqrt (px * px + py * py);
                else
                    error = std::abs (dx * py - dy * px) / std::sqrt (len2);

                if (depth < 16 && error > tolerance)
                {
                    self (self, xa, a, xm, m, depth + 1);
                    self (self, xm, m, xb, b, depth + 1);
                }
                else
                {
                    out.push_back (b);
                }
            };

            recurse (recurse, x0, pa, x1, pb, 0);
            return out;
        }

        //================ the analytic shapes ================================
        inline std::vector<Point> sampleLine (Point a, Point b,
                                              const SampleOptions& opt)
        {
            if (! (std::abs (b.x - a.x) > 1.0e-9)) return {};
            return sampleFunction ([a, b] (double x)
            {
                const double u = (x - a.x) / (b.x - a.x);
                return Point { x, a.y + (b.y - a.y) * u };
            }, a.x, b.x, opt);
        }

        inline std::vector<Point> sampleParabola (Point a, Point b, Point c,
                                                  const SampleOptions& opt);

        /** A circular arc through three points as a function of time. If the
            three points belong to different circle branches, a single-valued
            circle cannot join them. Use the same three points on a parabola
            instead of moving a placed point to the other branch. */
        inline std::vector<Point> sampleCircleArc (Point a, Point b, Point c,
                                                   const SampleOptions& opt)
        {
            Point ordered[] = { a, b, c };
            std::stable_sort (std::begin (ordered), std::end (ordered),
                              [] (Point left, Point right) { return left.x < right.x; });
            a = ordered[0]; b = ordered[1]; c = ordered[2];
            if (b.x - a.x <= 1e-9 || c.x - b.x <= 1e-9)
                return sampleLine (a, c, opt);

            const double x1 = a.x, y1 = a.y;
            const double x2 = b.x, y2 = b.y;
            const double x3 = c.x, y3 = c.y;
            const double d = 2.0 * (x1 * (y2 - y3) + x2 * (y3 - y1) + x3 * (y1 - y2));

            if (std::abs (d) < 1.0e-12)
                return sampleLine (a, c, opt);

            const double s1 = x1 * x1 + y1 * y1;
            const double s2 = x2 * x2 + y2 * y2;
            const double s3 = x3 * x3 + y3 * y3;
            const double cx = (s1 * (y2 - y3) + s2 * (y3 - y1) + s3 * (y1 - y2)) / d;
            const double cy = (s1 * (x3 - x2) + s2 * (x1 - x3) + s3 * (x2 - x1)) / d;
            const double r2 = (x1 - cx) * (x1 - cx) + (y1 - cy) * (y1 - cy);
            if (! (r2 > 1.0e-12))
                return sampleLine (a, c, opt);

            const double low = std::min ({ a.y, b.y, c.y });
            const double high = std::max ({ a.y, b.y, c.y });
            const double epsilon = 1e-9;
            if (low < cy - epsilon && high > cy + epsilon)
                return sampleParabola (a, b, c, opt);

            const double sign = high > cy + epsilon ? 1.0 : -1.0;
            return sampleFunction ([a, b, c, cx, cy, r2, sign] (double x)
            {
                if (upic::exactlyEqual (x, a.x)) return a;
                if (upic::exactlyEqual (x, b.x)) return b;
                if (upic::exactlyEqual (x, c.x)) return c;
                const double q = std::max (0.0, r2 - (x - cx) * (x - cx));
                return Point { x, cy + sign * std::sqrt (q) };
            }, a.x, c.x, opt);
        }

        /** The upper (direction >= 0) or lower half of the ellipse inscribed
            in the bounding drag's rectangle. The half is a function of x, so
            it is a pitch curve the model can hold. */
        inline std::vector<Point> sampleEllipse (Point a, Point b, int direction,
                                                 const SampleOptions& opt)
        {
            const double x0 = std::min (a.x, b.x);
            const double x1 = std::max (a.x, b.x);
            if (! (x1 - x0 > 1.0e-9)) return {};

            const double y0 = std::min (a.y, b.y);
            const double y1 = std::max (a.y, b.y);
            const double cx = (x0 + x1) * 0.5;
            const double rx = (x1 - x0) * 0.5;
            const double cy = (y0 + y1) * 0.5;
            const double ry = (y1 - y0) * 0.5;

            if (! (ry > 1.0e-9))
                return sampleLine ({ x0, cy }, { x1, cy }, opt);

            const double sign = direction < 0 ? 1.0 : -1.0;
            return sampleFunction ([cx, cy, rx, ry, sign] (double x)
            {
                const double q = std::clamp ((x - cx) / rx, -1.0, 1.0);
                return Point { x, cy + sign * ry * std::sqrt (std::max (0.0, 1.0 - q * q)) };
            }, x0, x1, opt);
        }

        /** The vertical parabola through three points (y as a function of
            x). If two points share an x the curve falls back to the straight
            line between the leftmost and rightmost points. */
        inline std::vector<Point> sampleParabola (Point a, Point b, Point c,
                                                  const SampleOptions& opt)
        {
            Point p[3] = { a, b, c };
            std::stable_sort (p, p + 3, [] (const Point& l, const Point& r)
            {
                return l.x < r.x;
            });

            const double x0 = p[0].x, x1 = p[1].x, x2 = p[2].x;
            const double d01 = x0 - x1, d02 = x0 - x2, d12 = x1 - x2;
            if (std::abs (d01 * d02 * d12) < 1.0e-12)
                return sampleLine (p[0], p[2], opt);

            return sampleFunction ([x0, x1, x2, y0 = p[0].y, y1 = p[1].y, y2 = p[2].y] (double x)
            {
                const double l0 = ((x - x1) * (x - x2)) / ((x0 - x1) * (x0 - x2));
                const double l1 = ((x - x0) * (x - x2)) / ((x1 - x0) * (x1 - x2));
                const double l2 = ((x - x0) * (x - x1)) / ((x2 - x0) * (x2 - x1));
                return Point { x, y0 * l0 + y1 * l1 + y2 * l2 };
            }, p[0].x, p[2].x, opt);
        }

        /** The exponential glissando: constant octaves per second. On the
            canvas's log-frequency axis it is a straight line. */
        inline std::vector<Point> sampleExponential (Point a, Point b,
                                                     const SampleOptions& opt)
        {
            return sampleLine (a, b, opt);
        }

        //================ the generators =====================================
        inline double waveAt (Kind kind, double p) noexcept
        {
            constexpr double twoPi = 6.283185307179586476925286766559;
            switch (kind)
            {
                case Kind::Sine:
                    return std::sin (twoPi * p);
                case Kind::Triangle:
                    return (2.0 / 3.1415926535897932384626433832795)
                           * std::asin (std::sin (twoPi * p));
                case Kind::Saw:
                {
                    const double f = p - std::floor (p + 0.5);
                    return 2.0 * f;
                }
                case Kind::Square:
                    return std::sin (twoPi * p) >= 0.0 ? 1.0 : -1.0;
                case Kind::CircleArc:
                case Kind::Ellipse:
                case Kind::Parabola:
                case Kind::Exponential:
                case Kind::RandomWalk:
                case Kind::count:
                default:
                    return 0.0;
            }
        }

        /** The sine, triangle, saw and square over the drag's bounding box.
            The waveform runs in log2 frequency around the box's vertical
            centre, so its amplitude is half the box's height in octaves. */
        inline std::vector<Point> sampleGenerator (Kind kind, Point a, Point b,
                                                   const ShapeSettings& settings,
                                                   const SampleOptions& opt)
        {
            const double x0 = std::min (a.x, b.x);
            const double x1 = std::max (a.x, b.x);
            if (! (x1 - x0 > 1.0e-9)) return {};

            const double y0 = std::min (a.y, b.y);
            const double y1 = std::max (a.y, b.y);
            const double cy = (y0 + y1) * 0.5;
            const double ry = (y1 - y0) * 0.5;

            const int cycles = (int) std::lround (std::clamp (settings.cycles, 1.0, 32.0));
            const double phase = settings.phase;
            const double spanPx = (x1 - x0) * std::max (1.0f, opt.plotWidthPx);

            // Enough samples to follow each cycle at this zoom: about one
            // sample every three pixels, but never fewer than eight a cycle.
            const double perCycle = std::max (8.0,
                std::ceil (spanPx / (double) std::max (1, cycles) / 3.0));
            int n = (int) std::ceil (perCycle * (double) cycles);
            const int maxSegments = std::max (1, opt.maxPoints - 1);
            n = std::clamp (n, 1, maxSegments);
            if (maxSegments >= 16) n = std::max (n, 16);

            std::vector<Point> out;
            out.reserve ((size_t) n + 1);
            for (int i = 0; i <= n; ++i)
            {
                const double u = (double) i / (double) n;
                double w = waveAt (kind, (double) cycles * u + phase);
                if (settings.direction < 0) w = -w;
                out.push_back ({ x0 + (x1 - x0) * u, clamp01 (cy - ry * w) });
            }
            return out;
        }

        /** The seeded random walk. The same seed and the same box reproduce
            the same points; the step is `walkStep` of half the box, and the
            direction adds a gentle upward or downward drift. */
        inline std::vector<Point> sampleRandomWalk (Point a, Point b,
                                                    const ShapeSettings& settings,
                                                    const SampleOptions& opt)
        {
            const double x0 = std::min (a.x, b.x);
            const double x1 = std::max (a.x, b.x);
            if (! (x1 - x0 > 1.0e-9)) return {};

            const double y0 = std::min (a.y, b.y);
            const double y1 = std::max (a.y, b.y);
            const double cy = (y0 + y1) * 0.5;
            const double ry = (y1 - y0) * 0.5;
            const double spanPx = (x1 - x0) * std::max (1.0f, opt.plotWidthPx);

            int n = (int) std::ceil (spanPx / 4.0);
            const int maxSegments = std::max (1, std::min (400, opt.maxPoints - 1));
            n = std::clamp (n, 1, maxSegments);
            if (maxSegments >= 16) n = std::max (n, 16);

            std::uint32_t state = (std::uint32_t) settings.seed;
            if (state == 0) state = 2654435769u; // a non-zero seed, never a colour
            auto next = [&state] () -> std::uint32_t
            {
                state ^= state << 13;
                state ^= state >> 17;
                state ^= state << 5;
                return state;
            };

            const double step = std::clamp (settings.walkStep, 0.01, 1.0) * ry;
            const double drift = settings.direction > 0 ? -step * 0.35
                               : settings.direction < 0 ?  step * 0.35 : 0.0;

            std::vector<Point> out;
            out.reserve ((size_t) n + 1);
            double y = cy;
            out.push_back ({ x0, y });
            for (int i = 1; i <= n; ++i)
            {
                const double u = (double) (next() % 2001u) / 1000.0 - 1.0;
                y += u * step + drift;
                y = std::clamp (y, y0, y1);
                out.push_back ({ x0 + (x1 - x0) * (double) i / (double) n, y });
            }
            return out;
        }

        //================ the dispatcher =====================================
        inline std::vector<Point> sampleShape (Kind kind, const Geometry& g,
                                               const ShapeSettings& settings,
                                               const SampleOptions& opt)
        {
            switch (kind)
            {
                case Kind::CircleArc:
                    return g.hasC ? sampleCircleArc (g.a, g.b, g.c, opt)
                                  : sampleCircleArc (g.a, g.b, g.b, opt);
                case Kind::Ellipse:
                    return sampleEllipse (g.a, g.b, settings.direction, opt);
                case Kind::Parabola:
                    return g.hasC ? sampleParabola (g.a, g.b, g.c, opt)
                                  : sampleParabola (g.a, g.b, g.b, opt);
                case Kind::Exponential:
                    return sampleExponential (g.a, g.b, opt);
                case Kind::Sine:
                case Kind::Triangle:
                case Kind::Saw:
                case Kind::Square:
                    return sampleGenerator (kind, g.a, g.b, settings, opt);
                case Kind::RandomWalk:
                    return sampleRandomWalk (g.a, g.b, settings, opt);
                case Kind::count:
                default:
                    return {};
            }
        }

        //================ the model's points =================================
        /** Turn the normalised points into the model's ArcPoints through the
            view's mapping, then clamp, sort, enforce the minimum spacing and
            the point cap. The result is never larger than `maxPoints`. */
        inline std::vector<ArcPoint> toArcPoints (const std::vector<Point>& points,
                                                  const SampleOptions& opt)
        {
            std::vector<ArcPoint> out;
            out.reserve (points.size());

            const double dur = std::max (0.0, opt.durationSec);
            const double tZoom = std::max (1.0e-9, opt.timeZoom);
            const double fZoom = std::max (1.0e-9, opt.freqZoom);

            for (const auto& p : points)
            {
                const Point q = clampPoint (p);
                double t = opt.timeOffset + q.x * dur / tZoom;
                t = std::clamp (t, 0.0, dur);

                double norm = (1.0 - q.y) / fZoom + opt.freqOffset;
                norm = std::clamp (norm, 0.0, 1.0);
                const double f = normYToFreqIn ((float) norm, opt.pitchLo, opt.pitchHi);

                out.push_back ({ t, f, 1.0f });
            }

            std::stable_sort (out.begin(), out.end(),
                              [] (const ArcPoint& l, const ArcPoint& r)
                              {
                                  return l.t < r.t;
                              });

            std::vector<ArcPoint> spaced;
            spaced.reserve (out.size());
            double lastT = -1.0e18;
            const double spacing = std::max (0.0, opt.minSpacingSec);
            for (const auto& p : out)
            {
                if (p.t <= lastT + spacing) continue;
                spaced.push_back (p);
                lastT = p.t;
            }

            const int cap = std::max (2, opt.maxPoints);
            if ((int) spaced.size() > cap)
            {
                std::vector<ArcPoint> thinned;
                thinned.reserve ((size_t) cap);
                const int n = (int) spaced.size();
                for (int i = 0; i < cap; ++i)
                {
                    const int index = (int) ((double) i * (double) (n - 1)
                                             / (double) (cap - 1) + 0.5);
                    thinned.push_back (spaced[(size_t) std::clamp (index, 0, n - 1)]);
                }
                spaced = std::move (thinned);
            }

            return spaced;
        }

        /** The convenience the Shape tool uses: sample the geometry and turn
            it into the model's points in one call. */
        inline std::vector<ArcPoint> sampleArcs (Kind kind, const Geometry& g,
                                                 const ShapeSettings& settings,
                                                 const SampleOptions& opt)
        {
            return toArcPoints (sampleShape (kind, g, settings, opt), opt);
        }
    }
}
