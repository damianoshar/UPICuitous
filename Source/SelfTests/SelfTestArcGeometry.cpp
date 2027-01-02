#include "../ExactValue.h"
#include <JuceHeader.h>
#include "SelfTest.h"

#include <cmath>
#include <limits>
#include <vector>

#include "../ArcGeometry.h"
#include "../CurveBeautify.h"
#include "../PieceLimits.h"
#include "../PitchContour.h"
#include "../UpicConstants.h"

//==============================================================================
// R2.3: the arc's geometry - the frame, the bounds and the transforms.
//
// The UPIC's page was a surface: a drawing could be turned, mirrored,
// aligned, stretched and repeated on it. Those operations live in the
// page's own NORMALISED space, and they are geometry, not data: they do
// not know what an arc is made of, they move a curve.
//
// R2.3 separates them - the review's R012, "Separate Arc data from
// geometry operations". This suite is the contract that separation has to
// keep: it pins the frame's conversions, the bounds of a scope, the
// pitch centre, the rule that writes a moved point back, and each
// transform with its edges.
//
// The suite reaches the geometry through the domain's own headers. It
// builds no window, no component tree and no engine: the geometry's rules
// are the model's rules.

namespace
{
    const double kPi = 3.14159265358979323846;

    // The page the checks are drawn on: 30 s, the default ambitus.
    upic::ArcFrame pageFrame() { return upic::ArcFrame { 30.0, upic::kDefaultPitchLo, upic::kDefaultPitchHi }; }

    // The length of a curve in the normalised space - the rotation has to
    // keep it.
    double lengthIn (const upic::Arc& a, const upic::ArcFrame& frame)
    {
        double len = 0.0;
        for (size_t i = 1; i < a.points.size(); ++i)
        {
            const double x0 = frame.normX (a.points[i-1].t), y0 = frame.normY (a.points[i-1].freq);
            const double x1 = frame.normX (a.points[i].t),   y1 = frame.normY (a.points[i].freq);
            len += std::sqrt ((x1-x0)*(x1-x0) + (y1-y0)*(y1-y0));
        }
        return len;
    }

    // Are the points in time order, and are their numbers in range?
    bool pointsAreSound (const upic::Arc& a, const upic::ArcFrame& frame)
    {
        for (size_t i = 0; i < a.points.size(); ++i)
        {
            const auto& p = a.points[i];
            if (! std::isfinite (p.t) || ! std::isfinite (p.freq)) return false;
            if (p.t < 0.0 || p.t > frame.duration) return false;
            if (p.freq < upic::kMinFreq || p.freq > upic::kMaxFreq) return false;
            if (i > 0 && a.points[i-1].t > p.t) return false;
        }
        return true;
    }
}

void upic::runArcGeometryChecks (upic::SelfTest& t)
{
    auto check = [&t] (bool ok, const juce::String& name, const juce::String& detail = {})
    {
        t.check (ok, name, detail);
    };

    {
        using namespace upic::pitch_contour;
        constexpr double rate = 48000.0;
        constexpr double startHz = 220.0;
        const double slope = std::log (3.0);
        std::vector<float> sweep ((size_t) rate);
        for (size_t i = 0; i < sweep.size(); ++i)
            sweep[i] = (float) (0.5 * std::sin (2.0 * kPi * startHz / slope * std::expm1 (slope * (double) i / rate)));

        Options options { 150.0, 900.0, -50.0, 0 };
        const auto go = [] (int) { return true; };
        const auto coarse = analyse (sweep.data(), (int) sweep.size(), rate, options, go, false);
        const auto refined = analyse (sweep.data(), (int) sweep.size(), rate, options, go);
        const auto error = [&] (const std::vector<Frame>& frames)
        {
            double worst = 0.0;
            for (const auto& f : frames)
            {
                if (f.hz <= 0.0) return 10000.0;
                worst = std::max (worst, std::abs (1200.0 * std::log2 (f.hz / (startHz * std::exp (slope * f.time)))));
            }
            return worst;
        };
        const auto coarseError = error (coarse);
        const auto refinedError = error (refined);
        check (coarse.size() >= 90 && coarseError < 50.0,
               "D15 downsampled sweep stays within 50 cents", juce::String (coarseError, 3) + " cents");
        check (refined.size() == coarse.size() && refinedError < 4.0 && refinedError < coarseError,
               "D15 full-rate refinement stays within 4 cents", juce::String (refinedError, 3) + " cents");

        std::fill (sweep.begin(), sweep.end(), 0.0001f);
        const auto silence = analyse (sweep.data(), (int) sweep.size(), rate, options, go);
        check (! silence.empty() && toArc (silence, 1.0, 8.0, 80.0, 1000.0).empty(),
               "D15 a silent input has no voiced points");
        int cancelledAt = 0;
        const auto cancelled = analyse (sweep.data(), (int) sweep.size(), rate, options, [&] (int percent)
        {
            cancelledAt = percent;
            return percent < 32;
        });
        check (cancelled.empty() && cancelledAt >= 32 && cancelledAt < 100,
               "D15 cancellation discards partial analysis");

        std::vector<Frame> dense;
        for (int i = 0; i <= 2300; ++i)
            dense.push_back ({ i / 2300.0, (i % 2 == 0 ? 50.0 : 800.0), 0.98 });
        dense.insert (dense.begin(), { 0.0, 300.0, minConfidence - 0.01 });
        const auto mapped = toArc (dense, 1.0, 120.0, 100.0, 500.0);
        bool ordered = mapped.size() == (size_t) limits::kMaxPointsPerArc;
        for (size_t i = 1; i < mapped.size(); ++i)
            ordered = ordered && mapped[i].t - mapped[i - 1].t >= 0.015
                      && mapped[i].freq >= 100.0 && mapped[i].freq <= 500.0;
        check (ordered && upic::exactlyEqual (mapped.front().freq, 100.0) && upic::exactlyEqual (mapped.front().t, 0.0) && upic::exactlyEqual (mapped.back().t, 120.0),
               "D15 trace mapping drops low confidence and caps, spaces and clamps score points");

        std::vector<Frame> noisy { { 0, 440, 1 }, { 1, 880, 1 }, { 2, 443, 1 },
                                   { 3, 0, 0 }, { 4, 223, 1 } };
        smoothVoicedFrames (noisy, 1);
        check (upic::exactlyEqual (noisy[1].hz, 443.0) && upic::exactlyEqual (noisy[3].hz, 0.0) && upic::exactlyEqual (noisy.back().hz, 223.0),
               "D15 median smoothing preserves unvoiced breaks");
    }

    const upic::ArcFrame frame = pageFrame();

    // --- the frame: the page's own normalised space ------------------------
    {
        check (std::abs (frame.normX (0.0) - 0.0) < 1e-12
               && std::abs (frame.normX (15.0) - 0.5) < 1e-12
               && std::abs (frame.normX (30.0) - 1.0) < 1e-12,
               "the frame maps the page's times to 0..1");
        check (std::abs (frame.normY (upic::kDefaultPitchLo) - 0.0) < 1e-9
               && std::abs (frame.normY (upic::kDefaultPitchHi) - 1.0) < 1e-9,
               "the frame maps the page's ambitus to 0..1");
        check (frame.normY (440.0) > frame.normY (220.0),
               "the frame's pitch axis grows with the pitch");
        check (std::abs (frame.denormX (frame.normX (12.5)) - 12.5) < 1e-9,
               "the frame's time conversion is its own inverse");
        check (std::abs (frame.denormY (frame.normY (440.0)) - 440.0) < 1e-6,
               "the frame's pitch conversion is its own inverse",
               juce::String (frame.denormY (frame.normY (440.0)), 4) + " Hz");
        check (std::abs (frame.denormX (0.5) - 15.0) < 1e-12
               && std::abs (frame.denormY (0.0) - upic::kDefaultPitchLo) < 1e-9
               && std::abs (frame.denormY (1.0) - upic::kDefaultPitchHi) < 1e-6,
               "the frame's way back is the page's own numbers");
    }

    // --- the frame: its edges ---------------------------------------------
    {
        const upic::ArcFrame noTime { 0.0, upic::kDefaultPitchLo, upic::kDefaultPitchHi };
        check (upic::exactlyEqual (noTime.normX (5.0), 0.0),
               "a frame without time puts everything at the start");

        const upic::ArcFrame noPitch { 30.0, 100.0, 100.0 };
        check (std::isfinite (noPitch.normY (200.0)),
               "a frame without an ambitus does not divide by zero");
        check (std::abs (noPitch.normY (100.0)) < 1e-9,
               "a frame without an ambitus puts its own pitch at the bottom");

        check (std::abs (frame.normY (0.5) - frame.normY (1.0)) < 1e-12,
               "a pitch below 1 Hz is read as 1 Hz");
    }

    // --- the bounds of a scope --------------------------------------------
    {
        upic::Arc a;
        a.id = 1;
        a.points = { { 5.0, 220.0, 1.0f }, { 15.0, 880.0, 1.0f } };
        upic::ArcRefs arcs { &a };

        const auto b = upic::arcBounds (arcs, frame);
        check (b.valid, "a scope with points has bounds");
        check (std::abs (b.x0 - frame.normX (5.0)) < 1e-12
               && std::abs (b.x1 - frame.normX (15.0)) < 1e-12,
               "the bounds reach the first and the last point in time");
        check (std::abs (b.y0 - frame.normY (220.0)) < 1e-12
               && std::abs (b.y1 - frame.normY (880.0)) < 1e-12,
               "the bounds reach the lowest and the highest pitch");
        check (std::abs (b.centreX() - (b.x0 + b.x1) * 0.5) < 1e-12
               && std::abs (b.centreY() - (b.y0 + b.y1) * 0.5) < 1e-12,
               "the centre of the bounds is their middle");

        upic::Arc empty;
        upic::ArcRefs emptyArcs { &empty };
        check (! upic::arcBounds (emptyArcs, frame).valid,
               "a scope without points has no bounds");

        const upic::ArcRefs nothing;
        check (! upic::arcBounds (nothing, frame).valid,
               "an empty scope has no bounds");

        upic::Arc c;
        c.id = 2;
        c.points = { { 20.0, 110.0, 1.0f } };
        upic::ArcRefs both { &a, &c };
        const auto b2 = upic::arcBounds (both, frame);
        check (std::abs (b2.x1 - frame.normX (20.0)) < 1e-12
               && std::abs (b2.y0 - frame.normY (110.0)) < 1e-12,
               "the bounds of a scope are the union of its arcs' bounds");

        upic::ArcRefs withNull { nullptr, &a };
        const auto b3 = upic::arcBounds (withNull, frame);
        check (b3.valid && std::abs (b3.x1 - b.x1) < 1e-12,
               "a scope with an arc that is not there still has bounds");
    }

    // --- the pitch centre --------------------------------------------------
    {
        upic::Arc a;
        a.points = { { 0.0, 440.0, 1.0f }, { 1.0, 880.0, 1.0f } };
        check (std::abs (upic::arcPitchCentre (a) - std::sqrt (440.0 * 880.0)) < 1e-6,
               "the pitch centre is the geometric mean of the pitches",
               juce::String (upic::arcPitchCentre (a), 4) + " Hz");
        const upic::Arc empty;
        check (upic::exactlyEqual (upic::arcPitchCentre (empty), 0.0),
               "an arc without points has no pitch centre");
    }

    // --- writing a moved point back ---------------------------------------
    {
        upic::ArcPoint p { 5.0, 440.0, 1.0f };
        upic::writeTransformedPoint (p, 7.0, 880.0, frame);
        check (upic::exactlyEqual (p.t, 7.0) && upic::exactlyEqual (p.freq, 880.0),
               "a moved point is written back");

        upic::writeTransformedPoint (p, -5.0, 1e300, frame);
        check (upic::exactlyEqual (p.t, 0.0) && upic::exactlyEqual (p.freq, upic::kMaxFreq),
               "a moved point stays inside the page and inside the model's range");

        upic::ArcPoint keep { 5.0, 440.0, 1.0f };
        upic::writeTransformedPoint (keep, std::numeric_limits<double>::quiet_NaN(),
                                     std::numeric_limits<double>::quiet_NaN(), frame);
        check (upic::exactlyEqual (keep.t, 5.0) && upic::exactlyEqual (keep.freq, 440.0),
               "a value that is not a number leaves the point as it was");

        upic::ArcPoint over { 5.0, 440.0, 1.0f };
        upic::writeTransformedPoint (over, 1000.0, 440.0, frame);
        check (upic::exactlyEqual (over.t, frame.duration),
               "a point that leaves the page is pulled back to its end");
    }

    // --- the rotation ------------------------------------------------------
    {
        upic::Arc a;
        a.id = 1;
        a.points = { { 5.0, 220.0, 1.0f }, { 10.0, 440.0, 1.0f }, { 15.0, 880.0, 1.0f } };
        upic::ArcRefs arcs { &a };
        const auto bounds = upic::arcBounds (arcs, frame);
        const double before = lengthIn (a, frame);
        upic::transformRotate (arcs, frame, bounds.centreX(), bounds.centreY(),
                               15.0 * kPi / 180.0);
        check (std::abs (before - lengthIn (a, frame)) < 1e-9,
               "the rotation keeps the length of the curve",
               juce::String (before, 6) + " -> " + juce::String (lengthIn (a, frame), 6));
        check (pointsAreSound (a, frame),
               "the rotation leaves the points sorted and in range");

        upic::Arc still;
        still.points = { { 5.0, 220.0, 1.0f } };
        upic::ArcRefs stillArcs { &still };
        upic::transformRotate (stillArcs, frame, 0.5, 0.5, 0.0);
        check (upic::exactlyEqual (still.points[0].t, 5.0) && upic::exactlyEqual (still.points[0].freq, 220.0),
               "a rotation of no angle changes nothing");

        upic::transformRotate (stillArcs, frame, 0.5, 0.5,
                               std::numeric_limits<double>::quiet_NaN());
        check (upic::exactlyEqual (still.points[0].t, 5.0) && upic::exactlyEqual (still.points[0].freq, 220.0),
               "a rotation with a broken angle changes nothing");
    }

    // --- the two mirrors ---------------------------------------------------
    {
        upic::Arc a;
        a.id = 1;
        a.points = { { 5.0, 220.0, 1.0f }, { 10.0, 440.0, 1.0f }, { 15.0, 880.0, 1.0f } };
        upic::ArcRefs arcs { &a };
        const auto bounds = upic::arcBounds (arcs, frame);
        const double t0 = a.points[0].t, t2 = a.points[2].t;

        upic::transformMirrorTime (arcs, frame, bounds.centreX());
        check (std::abs (a.points[0].t - (2.0 * bounds.centreX() * frame.duration - t2)) < 1e-6,
               "the mirror in time swaps the ends of the curve",
               juce::String (a.points[0].t, 4) + " / " + juce::String (a.points[2].t, 4));
        check (pointsAreSound (a, frame),
               "the mirror in time leaves the points sorted and in range");
        upic::transformMirrorTime (arcs, frame, bounds.centreX());
        check (std::abs (a.points[0].t - t0) < 1e-6 && std::abs (a.points[2].t - t2) < 1e-6,
               "the mirror in time is its own inverse");

        upic::transformMirrorTime (arcs, frame, std::numeric_limits<double>::quiet_NaN());
        check (std::abs (a.points[0].t - t0) < 1e-6,
               "a mirror with a broken axis changes nothing");
    }
    {
        upic::Arc a;
        a.id = 1;
        a.points = { { 5.0, 220.0, 1.0f }, { 10.0, 440.0, 1.0f }, { 15.0, 880.0, 1.0f } };
        upic::ArcRefs arcs { &a };
        const auto bounds = upic::arcBounds (arcs, frame);
        const double f0 = a.points[0].freq, f2 = a.points[2].freq;
        const double t0 = a.points[0].t;

        upic::transformMirrorPitch (arcs, frame, bounds.centreY());
        check (std::abs (a.points[0].freq - f2) < 1e-6
               && std::abs (a.points[2].freq - f0) < 1e-6,
               "the mirror in pitch turns the curve over",
               juce::String (a.points[0].freq, 3) + " / " + juce::String (a.points[2].freq, 3) + " Hz");
        check (std::abs (a.points[0].t - t0) < 1e-12,
               "the mirror in pitch leaves the times alone");
        upic::transformMirrorPitch (arcs, frame, bounds.centreY());
        check (std::abs (a.points[0].freq - f0) < 1e-6 && std::abs (a.points[2].freq - f2) < 1e-6,
               "the mirror in pitch is its own inverse");

        upic::transformMirrorPitch (arcs, frame, std::numeric_limits<double>::quiet_NaN());
        check (std::abs (a.points[0].freq - f0) < 1e-6,
               "a mirror with a broken axis changes nothing");
    }

    // --- the scale ---------------------------------------------------------
    {
        upic::Arc a;
        a.id = 1;
        a.points = { { 10.0, 220.0, 1.0f }, { 12.0, 880.0, 1.0f } };
        upic::ArcRefs arcs { &a };
        const auto bounds = upic::arcBounds (arcs, frame);

        upic::transformScale (arcs, frame, bounds.centreX(), bounds.centreY(), 1.0, 2.0);
        check (std::abs (a.points[1].freq / a.points[0].freq - 16.0) < 1e-3,
               "the pitch scale doubles the distance in octaves",
               juce::String (a.points[1].freq / a.points[0].freq, 4) + " (expect 16)");
        upic::transformScale (arcs, frame, bounds.centreX(), bounds.centreY(), 2.0, 1.0);
        check (std::abs ((a.points[1].t - a.points[0].t) - 4.0) < 1e-6,
               "the time scale doubles the time span",
               juce::String (a.points[1].t - a.points[0].t, 4) + " s");
        check (pointsAreSound (a, frame),
               "the scale leaves the points sorted and in range");

        const double timeSec = a.points[0].t;
        upic::transformScale (arcs, frame, bounds.centreX(), bounds.centreY(), 0.0, 1.0);
        check (upic::exactlyEqual (a.points[0].t, timeSec), "a scale of zero changes nothing");
        upic::transformScale (arcs, frame, bounds.centreX(), bounds.centreY(),
                              std::numeric_limits<double>::quiet_NaN(), 1.0);
        check (upic::exactlyEqual (a.points[0].t, timeSec), "a scale that is not a number changes nothing");
    }

    // --- the alignment -----------------------------------------------------
    {
        upic::Arc a, b;
        a.id = 1; a.points = { { 2.0, 220.0, 1.0f }, { 4.0, 440.0, 1.0f } };
        b.id = 2; b.points = { { 6.0, 330.0, 1.0f }, { 9.0, 660.0, 1.0f } };
        upic::ArcRefs arcs { &a, &b };

        upic::transformAlign (arcs, frame, 0);
        check (std::abs (a.startTime() - b.startTime()) < 1e-9
               && std::abs (a.startTime() - 2.0) < 1e-9,
               "the alignment of the starts takes the earliest start",
               juce::String (a.startTime(), 4) + " / " + juce::String (b.startTime(), 4));
    }
    {
        upic::Arc a, b;
        a.id = 1; a.points = { { 2.0, 220.0, 1.0f }, { 4.0, 440.0, 1.0f } };
        b.id = 2; b.points = { { 6.0, 330.0, 1.0f }, { 9.0, 660.0, 1.0f } };
        upic::ArcRefs arcs { &a, &b };

        upic::transformAlign (arcs, frame, 1);
        check (std::abs (a.endTime() - b.endTime()) < 1e-9
               && std::abs (a.endTime() - 9.0) < 1e-9,
               "the alignment of the ends takes the latest end",
               juce::String (a.endTime(), 4) + " / " + juce::String (b.endTime(), 4));
    }
    {
        upic::Arc a, b;
        a.id = 1; a.points = { { 2.0, 220.0, 1.0f }, { 4.0, 440.0, 1.0f } };
        b.id = 2; b.points = { { 6.0, 330.0, 1.0f }, { 9.0, 660.0, 1.0f } };
        upic::ArcRefs arcs { &a, &b };

        upic::transformAlign (arcs, frame, 2);
        check (std::abs (upic::arcPitchCentre (a) - upic::arcPitchCentre (b)) < 1e-6,
               "the alignment of the pitch gives the arcs the same pitch centre",
               juce::String (upic::arcPitchCentre (a), 3) + " / "
               + juce::String (upic::arcPitchCentre (b), 3));
        check (std::abs (a.startTime() - 2.0) < 1e-12 && std::abs (b.startTime() - 6.0) < 1e-12,
               "the alignment of the pitch leaves the times alone");
    }
    {
        upic::Arc a, b;
        a.id = 1; a.points = { { 2.0, 220.0, 1.0f }, { 4.0, 440.0, 1.0f } };
        b.id = 2; b.points = { { 6.0, 330.0, 1.0f }, { 9.0, 660.0, 1.0f } };
        upic::ArcRefs arcs { &a, &b, nullptr };
        upic::transformAlign (arcs, frame, 0);
        check (std::abs (a.startTime() - b.startTime()) < 1e-9,
               "the alignment skips an arc that is not there");
    }
    {
        const upic::ArcRefs nothing;
        upic::transformAlign (nothing, frame, 0);
        check (true, "the alignment of an empty scope does nothing");
    }

    // Selection layout works on starts and keeps each arc's duration.
    {
        using namespace upic::arc_layout;
        const auto close = [] (double a, double b) { return std::abs (a - b) < 1e-8; };
        const std::vector<Timing> arcs { { 1.12, 2.12 }, { 5.13, 6.13 }, { 6.87, 7.87 } };
        check (starts (arcs, Command::playhead, 8.0, 7.5, 4.0) == std::vector<double> { 7.0, 7.0, 7.0 },
               "D9 aligning to the playhead respects the longest arc at the page edge");
        check (starts (arcs, Command::grid, 8.0, 0.0, 4.0) == std::vector<double> { 1.0, 1.0, 1.0 },
               "D9 aligning to grid uses one common grid start");
        check (starts (arcs, Command::earliest, 8.0, 0.0, 0.0) == std::vector<double> { 1.12, 1.12, 1.12 },
               "D9 align to each other uses the earliest start");
        check (starts (arcs, Command::quantise, 8.0, 0.0, 4.0) == std::vector<double> { 1.0, 5.25, 6.75 },
               "D9 quantise rounds each start on its own");
        const auto distributed = starts (arcs, Command::distribute, 8.0, 0.0, 0.0);
        check (close (distributed[0], 1.12) && close (distributed[1], 3.995) && close (distributed[2], 6.87),
               "D9 distribute keeps the start span and spaces starts evenly");
        const std::vector<Timing> longMiddle { { 1.0, 2.0 }, { 2.0, 7.0 }, { 7.0, 8.0 } };
        check (starts (longMiddle, Command::distribute, 8.0, 0.0, 0.0) == std::vector<double> { 1.0, 3.0, 5.0 },
               "D9 distribute reduces spacing uniformly when a longer arc would run over the page");

        upic::Arc source;
        source.id = 7;
        source.waveformId = 3;
        source.points = { { 1.0, 440.0, 0.25f }, { 2.0, 880.0, 0.75f } };
        const auto copy = arrayCopy (source, upic::ArcFrame { 8.0, 220.0, 1200.0 }, 9, 20.0, 12.0);
        check (copy.id == 9 && copy.waveformId == 3 && upic::exactlyEqual (copy.startTime(), 7.0) && upic::exactlyEqual (copy.endTime(), 8.0)
                  && close (copy.points[0].freq, 880.0) && close (copy.points[1].freq, 1200.0)
                  && upic::exactlyEqual (copy.points[0].i, 0.25f),
               "D9 array copies preserve arc material and duration, transpose, and stay in the page");
    }

    {
        namespace beautify = upic::curve_beautify;
        using Kind = beautify::Kind;
        const upic::ArcFrame view { 8.0, 100.0, 6400.0 };
        const beautify::Scale pixels { 800.0, 400.0 };
        const auto makeCurve = [&] (const auto& y, double left = 0.1, double right = 0.9)
        {
            std::vector<upic::ArcPoint> points;
            for (int i = 0; i <= 80; ++i)
            {
                const double x = left + (right - left) * i / 80.0;
                points.push_back ({ view.denormX (x), view.denormY (y (x)), (float) i / 80.0f });
            }
            return points;
        };
        const auto error = [&] (const auto& points, const auto& y)
        {
            double sum = 0.0;
            for (const auto& point : points)
            {
                const double residual = view.normY (point.freq) - y (view.normX (point.t));
                sum += residual * residual;
            }
            return std::sqrt (sum / (double) points.size());
        };
        const auto line = [] (double x) { return 0.2 + 0.5 * x; };
        const auto circle = [] (double x) { return 0.30 + std::sqrt (0.32 * 0.32 - (x - 0.5) * (x - 0.5)); };
        const auto sine = [] (double x) { return 0.57 + 0.16 * std::sin (6.283185307179586 * 2.37 * x / 0.8 + 0.39); };
        const auto noisyContour = makeCurve ([&] (double x) { return line (x) + 0.03 * std::sin (370.0 * x); });
        const auto straightened = beautify::rewrite (noisyContour, view, pixels, { Kind::line }, 1000);
        check (straightened && error (straightened->points, line) < 0.15 * error (noisyContour, line)
                   && upic::exactlyEqual (straightened->points.front().t, noisyContour.front().t)
                   && upic::exactlyEqual (straightened->points.back().t, noisyContour.back().t)
                   && upic::exactlyEqual (straightened->points[30].i, noisyContour[30].i),
               "D12 least-squares line reduces noise and retains start, end and pressure knots");

        const auto circleInput = makeCurve (circle, 0.26, 0.74);
        const auto round = beautify::rewrite (circleInput, view, pixels, { Kind::circle }, 1000);
        check (round && error (round->points, circle) < 1e-8, "D12 circle fitting recovers a known branch");
        const auto sineInput = makeCurve (sine);
        const auto wave = beautify::rewrite (sineInput, view, pixels, { Kind::sine }, 1000);
        check (wave && error (wave->points, sine) < 0.0002, "D12 sine fitting recovers offset, amplitude, phase and fractional cycles");
        const auto recognizedLine = beautify::rewrite (makeCurve (line), view, pixels, {}, 1000);
        const auto recognizedCircle = beautify::rewrite (circleInput, view, pixels, {}, 1000);
        const auto recognizedSine = beautify::rewrite (sineInput, view, pixels, {}, 1000);
        check (recognizedLine && recognizedLine->kind == Kind::line
                   && recognizedCircle && recognizedCircle->kind == Kind::circle
                   && recognizedSine && recognizedSine->kind == Kind::sine,
               "D12 auto fit distinguishes lines, circular arcs and sines");

        const auto curve = [] (double x) { return 0.3 + 0.5 * x * x; };
        const auto rough = makeCurve ([&] (double x) { return curve (x) + 0.025 * std::sin (157.0796326794897 * (x - 0.1)); });
        const auto light = beautify::rewrite (rough, view, pixels, { Kind::smooth, beautify::Strength::light }, 1000);
        const auto heavy = beautify::rewrite (rough, view, pixels, { Kind::smooth, beautify::Strength::heavy }, 1000);
        check (light && heavy && error (heavy->points, curve) < error (light->points, curve)
                   && error (light->points, curve) < error (rough, curve)
                   && upic::exactlyEqual (heavy->points.front().freq, rough.front().freq) && upic::exactlyEqual (heavy->points.back().freq, rough.back().freq),
               "D12 spline strengths smooth a known contour and retain its end knots");

        const auto straight = makeCurve (line);
        const auto reduced = beautify::rewrite (straight, view, pixels, { Kind::reduce }, 1000);
        check (reduced && reduced->points.size() == 2 && upic::exactlyEqual (reduced->points.front().t, straight.front().t)
                   && upic::exactlyEqual (reduced->points.back().t, straight.back().t)
                   && upic::exactlyEqual (reduced->points.front().freq, straight.front().freq) && upic::exactlyEqual (reduced->points.back().i, straight.back().i),
               "D12 point reduction preserves both endpoint positions and pressure");
        auto pressure = straight;
        pressure[40].i = 1.0f;
        const auto pressureReduced = beautify::rewrite (pressure, view, pixels, { Kind::reduce }, 1000);
        check (pressureReduced && pressureReduced->points.size() > 2
                   && pressureReduced->points.size() < pressure.size(),
               "D12 point reduction keeps a pressure change on a straight arc");

        const std::vector<upic::ArcPoint> sparse { circleInput.front(), circleInput[40], circleInput.back() };
        const auto sampled = beautify::rewrite (sparse, view, pixels, { Kind::circle }, 6);
        check (sampled && sampled->points.size() <= 6 && sampled->points.size() > sparse.size()
                   && upic::exactlyEqual (sampled->points.front().t, sparse.front().t) && upic::exactlyEqual (sampled->points.back().t, sparse.back().t),
               "D12 resampling a sparse fit honors the remaining point budget");
        check (! beautify::rewrite ({ sparse.front() }, view, pixels, {}, 1000)
                   && ! beautify::rewrite (sparse, view, pixels, { Kind::line }, 2),
               "D12 an undersized selection or insufficient point budget refuses without a fit");
    }

    {
        upic::Arc source;
        source.id = 7;
        source.waveformId = 3;
        source.envelopeId = 4;
        source.channelId = 2;
        source.intensity = 0.6f;
        source.interp = upic::Arc::monotone;
        source.points = { { 1.0, 100.0, 0.25f }, { 2.5, 600.0, 0.75f } };
        const upic::ArcFrame range { 8.0, 80.0, 1500.0 };
        const auto generated = upic::generateHarmonicSeries (source, range, 3, false, 20);
        check (generated.arcs.size() == 2 && generated.clamped
                   && generated.arcs[0].id == 20 && generated.arcs[1].id == 21
                   && upic::exactlyEqual (generated.arcs[0].points[0].freq, 200.0) && upic::exactlyEqual (generated.arcs[0].points[1].freq, 1200.0)
                   && upic::exactlyEqual (generated.arcs[1].points[0].freq, 300.0) && upic::exactlyEqual (generated.arcs[1].points[1].freq, 1500.0),
               "D14 harmonics multiply pitch by harmonic number and report clipping at the page bound");
        const auto included = upic::generateHarmonicSeries (source, range, 16, true, 20);
        check (included.arcs.size() == 16 && upic::exactlyEqual (included.arcs.front().points[0].freq, source.points[0].freq)
                   && upic::exactlyEqual (included.arcs.back().points[1].t, source.points[1].t)
                   && upic::exactlyEqual (included.arcs.back().points[1].i, source.points[1].i)
                   && included.arcs.back().waveformId == source.waveformId
                   && included.arcs.back().envelopeId == source.envelopeId
                   && included.arcs.back().channelId == source.channelId
                   && included.arcs.back().interp == source.interp
                   && upic::exactlyEqual (included.arcs.back().intensity, source.intensity),
               "D14 the optional fundamental is a copy and the series preserves material and timing");
        check (upic::generateHarmonicSeries (source, range, 1, false, 20).arcs.empty()
                   && upic::generateHarmonicSeries (source, range, 17, true, 20).arcs.empty()
                   && upic::generateHarmonicSeries (source, range, 16, true, upic::limits::kMaxItemId).arcs.empty(),
               "D14 the helper refuses invalid harmonic numbers and overflowing IDs");
    }

    // --- the repeat --------------------------------------------------------
    {
        upic::Arc a;
        a.id = 7;
        a.waveformId = 3;
        a.envelopeId = 4;
        a.points = { { 2.0, 220.0, 1.0f }, { 4.0, 440.0, 1.0f } };
        upic::ArcRefs arcs { &a };

        const auto copies = upic::transformRepeat (arcs, frame, 4.0, 12.0, 2, 100);
        check (copies.size() == 2,
               "the repeat makes the copies it was asked for",
               juce::String (copies.size()));
        if (copies.size() == 2)
        {
            check (copies[0].id == 100 && copies[1].id == 101,
                   "the copies get their own ids",
                   juce::String (copies[0].id) + " / " + juce::String (copies[1].id));
            check (copies[0].id != a.id,
                   "a copy does not reuse the original's id");
            check (std::abs (copies[0].points[0].t - 6.0) < 1e-6
                   && std::abs (copies[1].points[0].t - 10.0) < 1e-6,
                   "each copy is one step further along",
                   juce::String (copies[0].points[0].t, 4) + " / "
                   + juce::String (copies[1].points[0].t, 4) + " s");
            check (std::abs (copies[0].points[0].freq - 440.0) < 1e-6
                   && std::abs (copies[1].points[0].freq - 880.0) < 1e-6,
                   "each copy is one step higher in pitch",
                   juce::String (copies[0].points[0].freq, 3) + " / "
                   + juce::String (copies[1].points[0].freq, 3) + " Hz");
            check (copies[0].waveformId == a.waveformId
                   && copies[0].envelopeId == a.envelopeId,
                   "a copy keeps the material of the original");
            check (pointsAreSound (copies[0], frame) && pointsAreSound (copies[1], frame),
                   "the copies are sorted and in range");
        }

        const auto again = upic::transformRepeat (arcs, frame, 4.0, 12.0, 2, 100);
        check (again.size() == 2 && again[0].id == 100 && again[1].id == 101,
               "the repeat is stable - the same input gives the same ids");

        check (upic::transformRepeat (arcs, frame, 4.0, 12.0, 0, 100).empty(),
               "a repeat of no copies makes no copies");
        check (upic::transformRepeat (arcs, frame,
                                      std::numeric_limits<double>::quiet_NaN(), 12.0, 2, 100).empty(),
               "a repeat with a broken offset makes no copies");

        const upic::ArcRefs nothing;
        check (upic::transformRepeat (nothing, frame, 4.0, 12.0, 2, 100).empty(),
               "a repeat of an empty scope makes no copies");
    }
}
