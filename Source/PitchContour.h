#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <vector>

#include "Arc.h"

namespace upic::pitch_contour
{
    struct Options
    {
        double minHz = 60.0, maxHz = 1200.0;
        double silenceDb = -50.0;
        int smoothing = 1; // radius of the median filter in voiced frames
    };

    struct Frame
    {
        double time = 0.0, hz = 0.0, confidence = 0.0;
    };

    constexpr double minConfidence = 0.76;
    constexpr int maxAnalysisFrames = 2400;

    // Normalized squared difference. Center each lag's paired window at
    // the same time so a sweep does not bias the refined period forwards.
    inline double difference (const float* signal, int centre, int width, int lag, int stride)
    {
        const int start = centre - (width + lag) / 2;
        double sumA = 0.0, sumB = 0.0, energy = 0.0, delta = 0.0;
        int count = 0;
        for (int i = start; i < start + width; i += stride)
        {
            const double a = signal[i], b = signal[i + lag];
            const double d = a - b;
            sumA += a; sumB += b;
            energy += a * a + b * b;
            delta += d * d;
            ++count;
        }
        // Remove DC from both windows and from the difference.
        const double den = energy - (sumA * sumA + sumB * sumB) / count;
        const double dc = sumA - sumB;
        return den > 1e-14 ? std::clamp ((delta - dc * dc / count) / den, 0.0, 2.0) : 2.0;
    }

    inline int firstPeriod (const float* signal, int centre, int width, int first, int last, double& score)
    {
        double left = difference (signal, centre, width, first - 1, 1);
        double value = difference (signal, centre, width, first, 1);
        for (int lag = first; lag <= last; ++lag)
        {
            const double right = difference (signal, centre, width, lag + 1, 1);
            if (value <= 1.0 - minConfidence && value <= left && value < right)
            {
                score = value;
                return lag;
            }
            left = value;
            value = right;
        }
        return 0;
    }

    inline void smoothVoicedFrames (std::vector<Frame>& frames, int radius)
    {
        if (radius <= 0) return;
        const auto original = frames;
        std::vector<double> pitches;
        pitches.reserve ((size_t) (radius * 2 + 1));
        for (size_t i = 0; i < frames.size(); ++i)
        {
            if (original[i].hz <= 0.0) continue;
            pitches.clear();
            pitches.push_back (original[i].hz);
            for (int direction : { -1, 1 })
                for (int step = 1; step <= radius; ++step)
                {
                    const int j = (int) i + direction * step;
                    if (j < 0 || j >= (int) original.size() || original[(size_t) j].hz <= 0.0) break;
                    pitches.push_back (original[(size_t) j].hz);
                }
            const auto middle = pitches.begin() + (std::ptrdiff_t) (pitches.size() / 2);
            std::nth_element (pitches.begin(), middle, pitches.end());
            if (pitches.size() % 2 != 0) frames[i].hz = *middle;
            else frames[i].hz = std::sqrt (*middle * *std::max_element (pitches.begin(), middle));
        }
    }

    // progress(percent) returns false to cancel. The mono source is borrowed
    // for the duration of this call. Unvoiced frames have zero Hz.
    template <typename Progress>
    std::vector<Frame> analyse (const float* signal, int samples, double rate, Options options,
                                Progress progress, bool refine = true)
    {
        if (signal == nullptr || samples < 16 || ! std::isfinite (rate) || rate < 1000.0 || rate > 768000.0
            || ! std::isfinite (options.minHz) || ! std::isfinite (options.maxHz) || ! std::isfinite (options.silenceDb)
            || options.minHz < 20.0 || options.maxHz <= options.minHz || options.maxHz > std::min (8000.0, rate * 0.4))
            return {};

        const int decimation = std::clamp ((int) (rate / (4.0 * options.maxHz)), 1,
                                             std::max (4, (int) (rate / 12000.0)));
        const double coarseRate = rate / decimation;
        const int coarseSize = samples / decimation;
        if (coarseSize < 12 || ! progress (0)) return {};
        std::vector<float> decimated;
        const float* coarse = signal;
        if (decimation > 1)
        {
            decimated.resize ((size_t) coarseSize);
            for (int i = 0; i < coarseSize; ++i)
            {
                double value = 0.0;
                for (int phase = 0; phase < decimation; ++phase) value += signal[i * decimation + phase];
                decimated[(size_t) i] = (float) (value / decimation);
                if ((i & 4095) == 0 && ! progress ((int) ((size_t) i * 10 / (size_t) coarseSize))) return {};
            }
            coarse = decimated.data();
        }

        const int first = std::max (2, (int) std::floor (coarseRate / options.maxHz));
        const int last = (int) std::ceil (coarseRate / options.minHz);
        const int coarseWidth = std::max (16, (int) std::ceil (coarseRate * std::max (0.024, 1.5 / options.minHz)));
        const int margin = (coarseWidth + last + 1) / 2 + 2;
        const int hop = std::max ({ 1, (int) (coarseRate * 0.010), (coarseSize + maxAnalysisFrames - 1) / maxAnalysisFrames });
        const double floorPower = std::pow (10.0, std::clamp (options.silenceDb, -100.0, 0.0) / 10.0);
        std::vector<Frame> result;
        for (int centre = margin; centre < coarseSize - margin; centre += hop)
        {
            if (! progress (10 + (int) (89.0 * centre / coarseSize))) return {};
            Frame frame { (centre * decimation + 0.5 * (decimation - 1)) / rate };
            const int start = centre - coarseWidth / 2;
            double sum = 0.0, squares = 0.0;
            for (int i = start; i < start + coarseWidth; ++i)
            {
                const double value = coarse[(size_t) i];
                sum += value;
                squares += value * value;
            }
            const double power = (squares - sum * sum / coarseWidth) / coarseWidth;
            if (power < floorPower || ! std::isfinite (power))
            {
                result.push_back (frame);
                continue;
            }

            double score = 0.0;
            const int period = firstPeriod (coarse, centre, coarseWidth, first, last, score);
            if (period != 0)
            {
                double offset = 0.0;
                int fullLag = period * decimation;
                if (refine)
                {
                    const int fullCentre = centre * decimation + decimation / 2;
                    const int width = coarseWidth * decimation;
                    const int minLag = std::max (2, (int) std::floor (rate / options.maxHz));
                    const int maxLag = (int) std::ceil (rate / options.minHz);
                    const int radius = std::max (decimation + 1, (int) std::ceil (0.08 * fullLag));
                    const int from = std::max (minLag, fullLag - radius);
                    const int to = std::min (maxLag, fullLag + radius);
                    score = std::numeric_limits<double>::infinity();
                    const auto evaluate = [&] (int lag)
                    {
                        return difference (signal, fullCentre, width, lag, std::max (1, decimation / 2));
                    };
                    for (int lag = from; lag <= to; ++lag)
                    {
                        const double value = evaluate (lag);
                        if (value < score) { fullLag = lag; score = value; }
                    }
                    if (std::isfinite (score))
                    {
                        const double left = evaluate (fullLag - 1), right = evaluate (fullLag + 1);
                        const double curvature = left + right - 2.0 * score;
                        if (curvature > 1e-12) offset = std::clamp (0.5 * (left - right) / curvature, -0.5, 0.5);
                    }
                }
                const double hz = rate / (fullLag + offset);
                if (score <= 1.0 - minConfidence && hz >= 0.97 * options.minHz && hz <= 1.03 * options.maxHz)
                {
                    frame.hz = std::clamp (hz, options.minHz, options.maxHz);
                    frame.confidence = 1.0 - score;
                }
            }
            result.push_back (frame);
        }
        smoothVoicedFrames (result, std::clamp (options.smoothing, 0, 8));
        return progress (100) ? result : std::vector<Frame>();
    }

    inline std::vector<ArcPoint> toArc (const std::vector<Frame>& frames, double sourceSpan,
                                        double duration, double pitchLo, double pitchHi)
    {
        std::vector<ArcPoint> points;
        if (sourceSpan <= 0.0 || duration <= 0.0) return points;
        const double spacing = std::min (0.015, duration / 500.0);
        for (const auto& frame : frames)
        {
            if (frame.hz <= 0.0 || frame.confidence < minConfidence) continue;
            const double time = duration * std::clamp (frame.time / sourceSpan, 0.0, 1.0);
            if (! points.empty() && time <= points.back().t + spacing) continue;
            points.push_back ({ time, std::clamp (frame.hz, pitchLo, pitchHi), 1.0f });
        }

        constexpr size_t cap = limits::kMaxPointsPerArc;
        if (points.size() <= cap) return points;
        std::vector<ArcPoint> thinned;
        thinned.reserve (cap);
        for (size_t i = 0; i < cap; ++i)
            thinned.push_back (points[i * (points.size() - 1) / (cap - 1)]);
        return thinned;
    }
}
