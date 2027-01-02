#pragma once

#include "ExactValue.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>
#include <limits>
#include <optional>
#include <utility>
#include <vector>

#include "ArcGeometry.h"

namespace upic::curve_beautify
{
    enum class Kind { automatic, line, circle, sine, smooth, reduce };
    enum class Strength { light, medium, heavy };

    struct Options
    {
        Kind kind = Kind::automatic;
        Strength strength = Strength::medium;
        double tolerance = 2.0;
    };

    // Coordinates use the canvas's linear time and log pitch axes. The fit
    // uses normalized page coordinates, while reduction measures pixels.
    struct Scale { double width, height; };
    struct Point { double x, y; };

    namespace detail
    {
        struct Fit
        {
            Kind kind = Kind::line;
            std::array<double, 4> p {};
            double error = std::numeric_limits<double>::infinity();

            double at (double x) const
            {
                if (kind == Kind::circle)
                    return p[1] + p[3] * std::sqrt (std::max (0.0, p[2] - (x - p[0]) * (x - p[0])));
                if (kind == Kind::sine)
                    return p[0] + p[1] * std::sin (p[3] * x) + p[2] * std::cos (p[3] * x);
                return p[0] + p[1] * x;
            }
        };

        // Small normal equations with a pivot on each column. A singular
        // fit is rejected rather than generating an unbounded contour.
        using Row = std::array<double, 3>;
        using Equations = std::array<std::array<double, 4>, 3>;

        inline void accumulate (Equations& eq, Row row, double target)
        {
            for (size_t r = 0; r < row.size(); ++r)
            {
                for (size_t c = 0; c < row.size(); ++c) eq[r][c] += row[r] * row[c];
                eq[r][3] += row[r] * target;
            }
        }

        inline std::optional<Row> solve (Equations eq)
        {
            for (size_t column = 0; column < 3; ++column)
            {
                size_t pivot = column;
                for (size_t row = column + 1; row < 3; ++row)
                    if (std::abs (eq[row][column]) > std::abs (eq[pivot][column])) pivot = row;
                std::swap (eq[pivot], eq[column]);
                const double divisor = eq[column][column];
                if (std::abs (divisor) < 1e-12) return {};
                for (size_t c = column; c < 4; ++c) eq[column][c] /= divisor;
                for (size_t row = 0; row < 3; ++row)
                {
                    if (row == column) continue;
                    const double factor = eq[row][column];
                    for (size_t c = column; c < 4; ++c) eq[row][c] -= factor * eq[column][c];
                }
            }
            return Row { eq[0][3], eq[1][3], eq[2][3] };
        }

        inline Fit scored (Fit fit, const std::vector<Point>& points)
        {
            double squareError = 0.0;
            for (const auto& point : points)
            {
                const double residual = point.y - fit.at (point.x);
                squareError += residual * residual;
            }
            fit.error = std::sqrt (squareError / (double) points.size());
            return fit;
        }

        inline Fit line (const std::vector<Point>& points)
        {
            Point mean {};
            for (const auto& p : points) { mean.x += p.x; mean.y += p.y; }
            mean.x /= (double) points.size();
            mean.y /= (double) points.size();
            double covariance = 0.0, variance = 0.0;
            for (const auto& p : points)
            {
                covariance += (p.x - mean.x) * (p.y - mean.y);
                variance += (p.x - mean.x) * (p.x - mean.x);
            }
            const double slope = variance > 0.0 ? covariance / variance : 0.0;
            return scored ({ Kind::line, { mean.y - slope * mean.x, slope } }, points);
        }

        inline Fit circle (const std::vector<Point>& points)
        {
            if (points.size() < 3) return {};
            const double x0 = (points.front().x + points.back().x) * 0.5;
            const double y0 = points.front().y;
            const double scale = points.back().x - points.front().x;
            Equations eq {};
            for (const auto& p : points)
            {
                const double x = (p.x - x0) / scale, y = (p.y - y0) / scale;
                accumulate (eq, { 2.0 * x, 2.0 * y, 1.0 }, x * x + y * y);
            }
            const auto coefficients = solve (eq);
            if (! coefficients) return {};
            const auto [x, y, constant] = *coefficients;
            const double cx = x0 + x * scale, cy = y0 + y * scale;
            const double radiusSquared = (constant + x * x + y * y) * scale * scale;
            const double left = points.front().x - cx, right = points.back().x - cx;
            if (! std::isfinite (radiusSquared) || radiusSquared <= 0.0
                || std::max (left * left, right * right) > radiusSquared + 1e-10)
                return {};
            const auto upper = scored ({ Kind::circle, { cx, cy, radiusSquared, 1.0 } }, points);
            const auto lower = scored ({ Kind::circle, { cx, cy, radiusSquared, -1.0 } }, points);
            return upper.error <= lower.error ? upper : lower;
        }

        inline Fit sine (const std::vector<Point>& points)
        {
            if (points.size() < 5) return {};
            constexpr double twoPi = 6.283185307179586;
            const double span = points.back().x - points.front().x;
            const double maxCycles = std::min (16.0, (double) (points.size() - 1) * 0.4);
            Fit best;
            double bestCycles = 0.0;
            const auto candidate = [&] (double cycles)
            {
                if (cycles < 0.25 || cycles > maxCycles) return;
                const double omega = twoPi * cycles / span;
                const double origin = points.front().x;
                Equations eq {};
                for (const auto& p : points)
                {
                    const double angle = omega * (p.x - origin);
                    accumulate (eq, { 1.0, std::sin (angle), std::cos (angle) }, p.y);
                }
                const auto coefficients = solve (eq);
                if (! coefficients) return;
                const auto [offset, s, c] = *coefficients;
                const double phase = omega * origin;
                auto fit = scored ({ Kind::sine, { offset, s * std::cos (phase) + c * std::sin (phase),
                                                  c * std::cos (phase) - s * std::sin (phase), omega } }, points);
                if (fit.error < best.error) { best = fit; bestCycles = cycles; }
            };

            for (double cycles = 0.25; cycles <= maxCycles; cycles += 0.125) candidate (cycles);
            for (double step = 0.0625; step >= 0.00005; step *= 0.5)
            {
                const double current = bestCycles;
                candidate (current - step);
                candidate (current + step);
            }
            return best;
        }

        // Relax the interior knots towards the time-weighted chord
        // between their neighbours, then interpolate with bounded cubic
        // Hermite segments. The strength controls the relaxation passes.
        inline std::vector<Point> smoothKnots (std::vector<Point> points, Strength strength)
        {
            const int passes = strength == Strength::light ? 1 : strength == Strength::heavy ? 12 : 4;
            auto next = points;
            for (int pass = 0; pass < passes; ++pass)
            {
                for (size_t i = 1; i + 1 < points.size(); ++i)
                {
                    const auto& a = points[i - 1];
                    const auto& b = points[i + 1];
                    const double fraction = (points[i].x - a.x) / (b.x - a.x);
                    const double chord = a.y + fraction * (b.y - a.y);
                    next[i].y = (points[i].y + chord) * 0.5;
                }
                points.swap (next);
            }
            return points;
        }

        inline double cubic (const std::vector<Point>& knots, double x)
        {
            const auto it = std::lower_bound (knots.begin(), knots.end(), x, [] (Point p, double t) { return p.x < t; });
            if (it == knots.begin()) return it->y;
            if (it == knots.end()) return knots.back().y;
            const size_t j = (size_t) (it - knots.begin());
            const auto a = knots[j - 1], b = knots[j];
            const auto before = knots[j >= 2 ? j - 2 : j - 1];
            const auto after = knots[std::min (j + 1, knots.size() - 1)];
            const double span = b.x - a.x, t = (x - a.x) / span;
            const double m0 = (b.y - before.y) / (b.x - before.x) * span;
            const double m1 = (after.y - a.y) / (after.x - a.x) * span;
            const double blend = t * t * (3.0 - 2.0 * t);
            const double pitch = a.y + (b.y - a.y) * blend
                               + t * (1.0 - t) * ((1.0 - t) * m0 - t * m1);
            return std::clamp (pitch, std::min (a.y, b.y), std::max (a.y, b.y));
        }

        inline std::vector<ArcPoint> reduce (const std::vector<ArcPoint>& input, const ArcFrame& frame,
                                             Scale scale, double tolerance)
        {
            std::vector<Point> screen;
            screen.reserve (input.size());
            for (const auto& point : input)
                screen.push_back ({ frame.normX (point.t) * scale.width, frame.normY (point.freq) * scale.height });
            using Range = std::pair<size_t, size_t>;
            std::vector<Range> pending { { 0, input.size() - 1 } };
            std::vector<bool> keep (input.size(), false);
            keep.front() = keep.back() = true;
            const double toleranceSquared = tolerance * tolerance;
            while (! pending.empty())
            {
                const auto [first, last] = pending.back();
                pending.pop_back();
                const auto a = screen[first], b = screen[last];
                const double dx = b.x - a.x, dy = b.y - a.y;
                const double squareLength = dx * dx + dy * dy;
                double worst = 1.0;
                size_t split = first;
                for (size_t i = first + 1; i < last; ++i)
                {
                    const double x = screen[i].x - a.x, y = screen[i].y - a.y;
                    const double projected = squareLength > 0.0 ? std::clamp ((x * dx + y * dy) / squareLength, 0.0, 1.0) : 0.0;
                    const double rx = x - projected * dx, ry = y - projected * dy;
                    const double time = dx > 0.0 ? x / dx : projected;
                    const double pressure = input[first].i + time * (input[last].i - input[first].i);
                    const double pressureError = (pressure - input[i].i) / 0.025;
                    const double error = std::max ((rx * rx + ry * ry) / toleranceSquared,
                                                  pressureError * pressureError);
                    if (error > worst) { worst = error; split = i; }
                }
                if (split != first)
                {
                    keep[split] = true;
                    pending.emplace_back (first, split);
                    pending.emplace_back (split, last);
                }
            }
            std::vector<ArcPoint> result;
            for (size_t i = 0; i < input.size(); ++i)
                if (keep[i]) result.push_back (input[i]);
            return result;
        }
    }

    struct Result { Kind kind; std::vector<ArcPoint> points; };

    inline std::optional<Result> rewrite (const std::vector<ArcPoint>& input, const ArcFrame& frame,
                                          Scale scale, Options options, size_t capacity)
    {
        if (input.size() < 2 || capacity < 2 || frame.duration <= 0.0
            || ! std::isfinite (scale.width) || ! std::isfinite (scale.height)
            || scale.width <= 0.0 || scale.height <= 0.0) return {};
        for (size_t i = 0; i < input.size(); ++i)
            if (! std::isfinite (input[i].t) || ! std::isfinite (input[i].freq) || input[i].freq <= 0.0
                || ! std::isfinite (input[i].i) || (i > 0 && input[i].t < input[i - 1].t))
                return {};
        if (options.kind == Kind::reduce)
        {
            if (! std::isfinite (options.tolerance) || options.tolerance <= 0.0) return {};
            auto reduced = detail::reduce (input, frame, scale, std::clamp (options.tolerance, 0.25, 32.0));
            if (reduced.size() > capacity) return {};
            for (auto& point : reduced)
            {
                point.t = std::clamp (point.t, 0.0, frame.duration);
                point.freq = std::clamp (point.freq, frame.pitchLo, frame.pitchHi);
            }
            return Result { Kind::reduce, std::move (reduced) };
        }
        if (input.size() > capacity || input.back().t - input.front().t <= 1e-9) return {};

        std::vector<Point> knots;
        std::vector<size_t> counts;
        for (const auto& point : input)
        {
            const Point normal { frame.normX (point.t), frame.normY (point.freq) };
            if (! knots.empty() && upic::exactlyEqual (knots.back().x, normal.x))
            {
                ++counts.back();
                knots.back().y += (normal.y - knots.back().y) / (double) counts.back();
            }
            else
            {
                knots.push_back (normal);
                counts.push_back (1);
            }
        }
        if (knots.size() < 2) return {};
        const size_t sampleCount = std::min (knots.size(), (size_t) 128);
        std::vector<Point> fitInput;
        for (size_t i = 0; i < sampleCount; ++i)
            fitInput.push_back (knots[i * (knots.size() - 1) / (sampleCount - 1)]);

        Kind kind = options.kind;
        detail::Fit fit;
        if (kind == Kind::automatic)
        {
            // Prefer a simple primitive when the fit differences are smaller
            // than a pixel. If none explains the contour, smooth the knots.
            const auto line = detail::line (fitInput);
            const auto circle = detail::circle (fitInput);
            const auto sine = detail::sine (fitInput);
            fit = line;
            double cost = line.error * scale.height;
            if (circle.error * scale.height + 0.5 < cost) { fit = circle; cost = circle.error * scale.height + 0.5; }
            if (sine.error * scale.height + 1.0 < cost) { fit = sine; cost = sine.error * scale.height + 1.0; }
            kind = cost <= 4.0 ? fit.kind : Kind::smooth;
        }
        else if (kind == Kind::line) fit = detail::line (fitInput);
        else if (kind == Kind::circle) fit = detail::circle (fitInput);
        else if (kind == Kind::sine) fit = detail::sine (fitInput);

        if (kind == Kind::smooth) knots = detail::smoothKnots (std::move (knots), options.strength);
        else if (! std::isfinite (fit.error)) return {};

        const auto pitchAt = [&] (double time)
        {
            const double x = frame.normX (time);
            const double y = kind == Kind::smooth ? detail::cubic (knots, x) : fit.at (x);
            return std::clamp (frame.denormY (std::clamp (y, 0.0, 1.0)), frame.pitchLo, frame.pitchHi);
        };

        auto output = input;
        for (auto& point : output)
        {
            const double pitch = pitchAt (point.t);
            if (std::abs (pitch - point.freq) > 1e-10 * point.freq) point.freq = pitch;
            point.freq = std::clamp (point.freq, frame.pitchLo, frame.pitchHi);
            point.t = std::clamp (point.t, 0.0, frame.duration);
        }

        // Add samples to sparse curved fits within the remaining arc
        // capacity. Original knots and their pressure values are retained.
        size_t target = output.size();
        if (kind == Kind::circle || (kind == Kind::smooth && knots.size() >= 3)) target = 32;
        if (kind == Kind::sine)
            target = std::max ((size_t) 32, (size_t) std::ceil (fit.p[3] * (knots.back().x - knots.front().x) * 3.0));
        target = std::min (target, capacity);
        if (target > input.size())
        {
            const size_t steps = target - input.size() + 1;
            const double start = input.front().t, span = input.back().t - start;
            for (size_t i = 1; i < steps; ++i)
            {
                const double time = start + span * (double) i / (double) steps;
                if (time <= 0.0 || time >= frame.duration) continue;
                const auto right = std::upper_bound (input.begin(), input.end(), time,
                    [] (double t, const ArcPoint& point) { return t < point.t; });
                const auto& a = *std::prev (right);
                if (upic::exactlyEqual (time, a.t)) continue;
                const float intensity = (float) (a.i + (time - a.t) / (right->t - a.t) * (right->i - a.i));
                output.push_back ({ time, pitchAt (time), intensity });
            }
            std::stable_sort (output.begin(), output.end(), [] (const ArcPoint& a, const ArcPoint& b) { return a.t < b.t; });
        }
        return Result { kind, std::move (output) };
    }
}
