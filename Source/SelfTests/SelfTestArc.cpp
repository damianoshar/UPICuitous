#include "../ExactValue.h"
#include <JuceHeader.h>
#include "../UpicEngine.h"
#include "SelfTest.h"

#include <cmath>
#include <limits>

#include "../Arc.h"
#include "../ArcCodec.h"
#include "../AdditiveVoice.h"   // the bank's own ceiling, quoted not repeated
#include "../PieceLimits.h"
#include "../UpicConstants.h"

//==============================================================================
// R2.2: the arc - its transformations, its interpolation and its codec.
//
// Arc.h is the model's central type: the drawn pitch curve. It carries the
// arc's data (the points, the material, the settings), the four classical
// transformations of a drawn curve, the interpolation the engine reads per
// sample, and the `juce::var` serialization that writes it into a piece.
//
// R2.2 moves the serialization out of the class - the codec edge, where the
// plan keeps the JUCE value types - so that Arc.h itself can be free of the
// GUI. This suite is the contract that move has to keep: it pins what the
// arc does, so the move can be checked against something more precise than
// the golden render.
//
// The suite reaches the arc through the domain's own headers. It builds no
// window, no component tree and no engine: the arc's rules are the model's
// rules.

namespace
{
    // The suite talks to the codec through these two helpers, so the move
    // that renames the codec's entry points touches the suite in one place
    // only - the checks themselves stay exactly as they are.
    juce::var encode (const upic::Arc& a) { return upic::arcToVar (a); }
    upic::Arc decode (const juce::var& v) { return upic::arcFromVar (v); }
}

void upic::runArcChecks (upic::SelfTest& t)
{
    auto check = [&t] (bool ok, const juce::String& name, const juce::String& detail = {})
    {
        t.check (ok, name, detail);
    };

    // --- the arc a model starts with --------------------------------------
    {
        const upic::Arc a;
        check (a.id == 0 && a.waveformId == 0 && a.envelopeId == 0,
               "a new arc has no id and no material");
        check (upic::exactlyEqual (a.intensity, 0.8f),
               "a new arc is at the default intensity", juce::String (a.intensity, 2));
        check (! a.muted && a.mode == 0 && a.sampleId == 1,
               "a new arc is an oscillator on the first sample slot");
        check (upic::exactlyEqual (a.refFreq, 261.63),
               "a new arc's unison is C4", juce::String (a.refFreq, 2));
        check (a.waveUse == upic::Arc::waveAsOscillator,
               "a new arc is only the timbre");
        check (upic::exactlyEqual (a.modRate, 1.0) && upic::exactlyEqual (a.modDepth, 0.0),
               "a new arc has no modulation");
        check (upic::exactlyEqual (a.pmRatio, 2.0) && upic::exactlyEqual (a.pmIndex, 1.5) && a.pmOps == 2,
               "a new arc is a 2-operator phase modulator");
        check (a.stepDivisions == 0,
               "a new arc is played in the continuum");
        check (a.amplitudeTableId == -1 && a.modulatorArcId == -1,
               "a new arc has no table and no modulator");
        check (a.channelId == 0 && a.space == 0,
               "a new arc is on the main channel, in the page's own space");
        check (a.pitchMode == -1 && ! a.reversed,
               "a new arc follows the tab and plays forward");
        check (a.points.empty() && upic::exactlyEqual (a.startTime(), 0.0) && upic::exactlyEqual (a.endTime(), 0.0),
               "a new arc has no points and no span");
    }

    // --- the span ----------------------------------------------------------
    {
        upic::Arc a;
        a.points = { { 0.0, 440.0, 1.0f }, { 2.0, 880.0, 0.5f } };
        check (upic::exactlyEqual (a.startTime(), 0.0) && upic::exactlyEqual (a.endTime(), 2.0),
               "the span is the first and the last point");
    }

    // --- the transposition (the pitch mirror's other half) -----------------
    {
        upic::Arc a;
        a.points = { { 0.0, 440.0, 1.0f }, { 1.0, 880.0, 1.0f } };
        a.refFreq = 261.63;
        a.transpose (12.0);
        check (std::abs (a.points[0].freq - 880.0) < 1e-9
               && std::abs (a.points[1].freq - 1760.0) < 1e-9,
               "a transposition moves every drawn pitch by the semitones",
               juce::String (a.points[0].freq, 1) + " / "
               + juce::String (a.points[1].freq, 1) + " Hz");
        check (upic::exactlyEqual (a.refFreq, 261.63),
               "a transposition leaves the material's unison where it is");

        upic::Arc none;
        none.points = { { 0.0, 440.0, 1.0f } };
        none.transpose (0.0);
        check (upic::exactlyEqual (none.points[0].freq, 440.0),
               "a transposition of zero semitones changes nothing");

        upic::Arc empty;
        empty.transpose (12.0);
        check (empty.points.empty(),
               "a transposition of an empty arc changes nothing");

        upic::Arc top;
        top.points = { { 0.0, upic::kMaxFreq, 1.0f } };
        top.transpose (12.0);
        check (upic::exactlyEqual (top.points[0].freq, upic::kMaxFreq),
               "a transposed pitch stays inside the model's range");
    }

    // --- the inversion (the pitch mirror) ----------------------------------
    {
        upic::Arc a;
        a.points = { { 0.0, 440.0, 1.0f }, { 1.0, 880.0, 1.0f } };
        a.invertPitch();
        check (std::abs (a.points[0].freq - 880.0) < 1e-6
               && std::abs (a.points[1].freq - 440.0) < 1e-6,
               "an inversion mirrors the contour about the arc's own centre",
               juce::String (a.points[0].freq, 1) + " / "
               + juce::String (a.points[1].freq, 1) + " Hz");
        a.invertPitch();
        check (std::abs (a.points[0].freq - 440.0) < 1e-6
               && std::abs (a.points[1].freq - 880.0) < 1e-6,
               "an inversion is its own inverse");

        upic::Arc one;
        one.points = { { 0.0, 440.0, 1.0f } };
        one.invertPitch();
        check (upic::exactlyEqual (one.points[0].freq, 440.0),
               "a single-point arc is not inverted");
    }

    // --- the retrograde (the time mirror) ----------------------------------
    {
        upic::Arc a;
        a.points = { { 0.0, 220.0, 1.0f }, { 1.0, 880.0, 1.0f }, { 2.0, 440.0, 1.0f } };
        a.retrograde();
        check (a.points.size() == 3
               && upic::exactlyEqual (a.points[0].t, 0.0) && upic::exactlyEqual (a.points[1].t, 1.0) && upic::exactlyEqual (a.points[2].t, 2.0),
               "a retrograde turns the curve back inside its own span");
        check (upic::exactlyEqual (a.points[0].freq, 440.0) && upic::exactlyEqual (a.points[2].freq, 220.0),
               "a retrograde reads the contour backwards");
        a.retrograde();
        check (upic::exactlyEqual (a.points[0].t, 0.0) && upic::exactlyEqual (a.points[0].freq, 220.0),
               "a retrograde is its own inverse");

        upic::Arc one;
        one.points = { { 0.0, 440.0, 1.0f } };
        one.retrograde();
        check (upic::exactlyEqual (one.points[0].t, 0.0),
               "a single-point arc is not retrograde");
    }

    // --- the time scale ----------------------------------------------------
    {
        upic::Arc stretch;
        stretch.points = { { 1.0, 440.0, 1.0f }, { 2.0, 880.0, 1.0f } };
        stretch.scaleTime (2.0);
        check (upic::exactlyEqual (stretch.points[0].t, 1.0) && upic::exactlyEqual (stretch.points[1].t, 3.0),
               "a time scale stretches the curve from its own start",
               juce::String (stretch.points[1].t, 2) + " s");

        upic::Arc squeeze;
        squeeze.points = { { 1.0, 440.0, 1.0f }, { 2.0, 880.0, 1.0f } };
        squeeze.scaleTime (0.5);
        check (upic::exactlyEqual (squeeze.points[0].t, 1.0) && upic::exactlyEqual (squeeze.points[1].t, 1.5),
               "a time scale compresses the curve from its own start",
               juce::String (squeeze.points[1].t, 2) + " s");

        upic::Arc none;
        none.points = { { 1.0, 440.0, 1.0f }, { 2.0, 880.0, 1.0f } };
        none.scaleTime (0.0);
        check (upic::exactlyEqual (none.points[1].t, 2.0),
               "a time scale of zero changes nothing");
        none.scaleTime (std::numeric_limits<double>::quiet_NaN());
        check (upic::exactlyEqual (none.points[1].t, 2.0),
               "a time scale that is not a number changes nothing");

        upic::Arc longArc;
        longArc.points = { { 0.0, 440.0, 1.0f }, { upic::kMaxPageSeconds, 880.0, 1.0f } };
        longArc.scaleTime (4.0);
        check (upic::exactlyEqual (longArc.points[1].t, upic::kMaxPageSeconds),
               "a stretched curve stays inside the page");
    }

    // --- the interpolation the engine reads per sample ---------------------
    {
        upic::Arc a;
        a.points = { { 0.0, 440.0, 0.2f }, { 1.0, 880.0, 0.8f } };
        check (std::abs (a.freqAt (0.5) - std::sqrt (440.0 * 880.0)) < 1e-6,
               "the pitch is interpolated in the log domain",
               juce::String (a.freqAt (0.5), 4) + " Hz");
        check (upic::exactlyEqual (a.freqAt (-1.0), 440.0),
               "before the first point the pitch is the first point's");
        check (upic::exactlyEqual (a.freqAt (2.0), 880.0),
               "after the last point the pitch is the last point's");

        const upic::Arc empty;
        check (upic::exactlyEqual (empty.freqAt (1.0), 440.0),
               "an empty arc sounds the middle of the range");

        check (std::abs (a.lifeAt (0.0) - 0.0f) < 1e-6f
               && std::abs (a.lifeAt (0.5) - 0.5f) < 1e-6f
               && std::abs (a.lifeAt (1.0) - 1.0f) < 1e-6f,
               "the life runs from 0 to 1 over the arc's own span");
        check (upic::exactlyEqual (a.lifeAt (-1.0), 0.0f) && upic::exactlyEqual (a.lifeAt (9.0), 1.0f),
               "the life is clamped outside the span");
        check (upic::exactlyEqual (empty.lifeAt (1.0), 0.0f),
               "an empty arc has no life");

        check (std::abs (a.intensityAt (0.5) - 0.5f) < 1e-6f,
               "the pressure is interpolated linearly");
        check (upic::exactlyEqual (a.intensityAt (-1.0), 0.2f) && upic::exactlyEqual (a.intensityAt (2.0), 0.8f),
               "the pressure is held outside the span");
        check (upic::exactlyEqual (empty.intensityAt (1.0), 1.0f),
               "an empty arc has no pressure");
    }

    // --- the cursor the audio thread walks with ----------------------------
    {
        upic::Arc a;
        a.points = { { 0.0, 440.0, 1.0f }, { 1.0, 660.0, 1.0f },
                     { 2.0, 880.0, 1.0f }, { 3.0, 1320.0, 1.0f } };

        upic::Arc::PitchCursor c;
        check (std::abs (a.freqAt (2.5, c) - a.freqAt (2.5)) < 1e-12,
               "the cursor answers like the plain lookup");
        check (std::abs (a.freqAt (0.5, c) - a.freqAt (0.5)) < 1e-12,
               "the cursor follows the time backwards");
        check (std::abs (a.freqAt (1.5, c) - a.freqAt (1.5)) < 1e-12,
               "the cursor follows the time forwards");
        check (std::abs (a.intensityAt (1.5, c) - a.intensityAt (1.5)) < 1e-6f,
               "the cursor reads the pressure as well");
    }

    {
        using Arc = upic::Arc;
        Arc a;
        a.points = { { 0.0, 100.0, 0.2f }, { 1.0, 400.0, 0.8f }, { 3.0, 800.0, 0.4f } };
        const upic::Page::SpaceMap identity;
        const auto expected = [] (double octaves) { return 100.0 * std::pow (2.0, octaves); };
        const auto near = [] (double x, double y) { return std::abs (x - y) < 1e-8; };
        const double midpoint[] { 200.0, expected (1.125), 100.0, expected (1.0 + (2.5 - 6.0 / 7.0) / 8.0) };
        bool exact = true, interior = true, pressure = true, cursors = true;
        const auto shapeHash = Arc::geometryFingerprint (a.points);
        for (int mode = Arc::linear; mode <= Arc::monotone; ++mode)
        {
            a.interp = mode;
            Arc::PitchCursor cursor;
            const auto pitch = [&] (double time) { return UpicEngine::arcPitch (a, time, identity, cursor); };
            interior = interior && near (pitch (0.5), midpoint[mode]);
            for (const auto& p : a.points) exact = exact && near (pitch (p.t), p.freq);
            exact = exact && near (pitch (-1.0), 100.0) && near (pitch (4.0), 800.0);
            for (const double time : { 0.125, 0.99, 1.0, 1.25, 2.98, 1.0, 0.99, 0.2 })
                cursors = cursors && upic::exactlyEqual (pitch (time), UpicEngine::arcPitch (a, time, identity));
            pressure = pressure && std::abs (a.intensityAt (0.5, cursor) - 0.5f) < 1e-6f
                                && std::abs (a.intensityAt (2.0, cursor) - 0.6f) < 1e-6f;
        }
        check (interior, "D13 playback matches known nonuniform three-knot interpolation values");
        check (exact && cursors, "D13 all modes reach the knots and the reversible cursor agrees with random access");
        check (pressure && Arc::geometryFingerprint (a.points) == shapeHash,
               "D13 intensity stays linear and interpolation is outside the geometry fingerprint");

        a.interp = Arc::stepped;
        check (upic::exactlyEqual (a.freqAt (0.99999), 100.0) && upic::exactlyEqual (a.freqAt (1.0), 400.0) && upic::exactlyEqual (a.freqAt (2.99999), 400.0),
               "D13 stepped pitch holds the left frequency until the next knot");
        a.interp = Arc::smooth;
        const double dt = 1e-5;
        const auto logAt = [&] (double time) { return std::log2 (a.freqAt (time)); };
        const double before = (logAt (1.0) - logAt (1.0 - dt)) / dt;
        const double after = (logAt (1.0 + dt) - logAt (1.0)) / dt;
        check (std::abs (before - 1.0) < 1e-4 && std::abs (after - 1.0) < 1e-4,
               "D13 nonuniform Catmull-Rom has one continuous tangent at a knot");

        a.points = { { 0.0, 0.1 }, { 0.5, 8000.0 }, { 2.0, 100.0 }, { 3.0, 100.0 }, { 4.0, 500.0 } };
        a.interp = Arc::monotone;
        bool staysInside = true;
        for (size_t s = 1; s < a.points.size(); ++s)
        {
            const auto l = a.points[s - 1], r = a.points[s];
            double previous = l.freq;
            for (int i = 1; i <= 80; ++i)
            {
                const double time = l.t + (r.t - l.t) * (double) i / 80.0;
                const double value = a.freqAt (time);
                staysInside = staysInside && value >= std::min (l.freq, r.freq) && value <= std::max (l.freq, r.freq)
                    && (l.freq < r.freq ? value >= previous : value <= previous);
                previous = value;
            }
        }
        check (staysInside, "D13 PCHIP stays monotone on rises, falls and flats, including sub-Hz points");
        a.points = { { 0.0, 100.0 }, { 1.0, 200.0 }, { 1.0, 400.0 }, { 2.0, 800.0 } };
        check (upic::exactlyEqual (a.freqAt (1.0), 200.0) && a.freqAt (1.0 + dt) >= 400.0 && a.freqAt (1.0 - dt) < 200.0,
               "D13 a repeated time keeps the pitch discontinuity and a deterministic exact-knot value");
    }

    {
        using Arc = upic::Arc;
        Arc arc;
        const auto absent = decode (encode (arc));
        check (! encode (arc).hasProperty ("interp") && absent.interp == Arc::linear,
               "D13 default interpolation is omitted and older arcs remain linear");
        bool roundTrips = true;
        for (int mode = Arc::smooth; mode <= Arc::monotone; ++mode)
        {
            arc.interp = mode;
            const auto encoded = encode (arc);
            roundTrips = roundTrips && (int) encoded.getProperty ("interp", 0) == mode && decode (encoded).interp == mode;
        }
        check (roundTrips, "D13 non-default interpolation modes survive codec round trips");
        check (decode (juce::JSON::parse (R"({"interp":-20})")).interp == Arc::linear
                   && decode (juce::JSON::parse (R"({"interp":99999999999})")).interp == Arc::monotone,
               "D13 the codec clamps past both interpolation limits");
    }

    // --- the codec: the round trip ----------------------------------------
    {
        upic::Arc a;
        a.id = 7; a.waveformId = 3; a.envelopeId = 4;
        a.intensity = 0.35f; a.muted = true; a.mode = 2; a.sampleId = 5;
        a.refFreq = 123.45;
        a.waveUse = upic::Arc::waveAlsoFrequency; a.modRate = 3.5; a.modDepth = 0.25;
        a.pmRatio = 3.0; a.pmIndex = 4.5; a.pmIndexEnv = 2; a.pmFeedback = 0.5;
        a.pmOps = 4;
        a.pmR2 = 1.5; a.pmR3 = 2.5;
        a.pmI2 = 4.5; a.pmI3 = 5.5;
        a.stepDivisions = 12; a.amplitudeTableId = 2; a.modulatorArcId = 9;
        a.modTarget = 1; a.modArcDepth = 0.75; a.modAlign = 1;
        a.channelId = 3; a.space = 2;
        a.pitchMode = 1; a.reversed = true;
        a.points = { { 0.25, 440.0, 0.5f }, { 1.75, 880.0, 1.0f } };

        const upic::Arc back = decode (encode (a));
        check (back.id == 7 && back.waveformId == 3 && back.envelopeId == 4,
               "the arc's references travel with the piece");
        check (std::abs (back.intensity - 0.35f) < 1e-6f && back.muted,
               "the arc's level and its mute travel with the piece");
        check (back.mode == 2 && back.sampleId == 5
               && std::abs (back.refFreq - 123.45) < 1e-9,
               "the arc's material travels with the piece");
        check (back.waveUse == upic::Arc::waveAlsoFrequency
               && std::abs (back.modRate - 3.5) < 1e-9
               && std::abs (back.modDepth - 0.25) < 1e-9,
               "the polyagogy travels with the piece");
        check (std::abs (back.pmRatio - 3.0) < 1e-9
               && std::abs (back.pmIndex - 4.5) < 1e-9
               && back.pmIndexEnv == 2
               && std::abs (back.pmFeedback - 0.5) < 1e-9
               && back.pmOps == 4,
               "the phase modulator's settings travel with the piece");
        check (std::abs (back.pmR2 - 1.5) < 1e-9
               && std::abs (back.pmR3 - 2.5) < 1e-9,
               "the phase modulator's ratios travel with the piece");
        check (std::abs (back.pmI2 - 4.5) < 1e-9
               && std::abs (back.pmI3 - 5.5) < 1e-9,
               "the phase modulator's indices travel with the piece");
        check (back.stepDivisions == 12 && back.amplitudeTableId == 2,
               "the discrete space and the amplitude table travel with the piece");
        check (back.modulatorArcId == 9 && back.modTarget == 1
               && std::abs (back.modArcDepth - 0.75) < 1e-9 && back.modAlign == 1,
               "the modulator travels with the piece");
        check (back.channelId == 3 && back.space == 2,
               "the channel and the frequency space travel with the piece");
        check (back.pitchMode == 1 && back.reversed,
               "the per-arc overrides travel with the piece");
        check (back.points.size() == 2
               && std::abs (back.points[0].t - 0.25) < 1e-9
               && std::abs (back.points[1].freq - 880.0) < 1e-9,
               "the drawn points travel with the piece");
        check (std::abs (back.points[0].i - 0.5f) < 1e-6f,
               "the pressure travels with the piece");
    }

    {
        upic::Arc arc;
        arc.mode = 3;
        arc.pmOps = 4;
        arc.pmR3 = 3.13;
        const auto expected = encode (arc);
        auto legacy = encode (arc);
        legacy.getDynamicObject()->setProperty ("pmR4", 11.25);
        legacy.getDynamicObject()->setProperty ("pmI4", 7.0);
        const auto canonical = encode (decode (legacy));
        check (! canonical.hasProperty ("pmR4") && ! canonical.hasProperty ("pmI4")
               && juce::JSON::toString (canonical, true) == juce::JSON::toString (expected, true),
               "Retired PM keys do not alter the canonical four-operator arc");
    }

    // --- the codec: the defaults of an arc that is not there --------------
    {
        const upic::Arc a = decode (juce::JSON::parse ("{}"));
        check (a.id == 0 && a.points.empty(),
               "an arc that is not there is an empty arc");
        check (upic::exactlyEqual (a.intensity, 0.8f) && ! a.muted && a.mode == 0,
               "an arc that is not there is a plain oscillator");
        check (a.sampleId == 1 && std::abs (a.refFreq - 261.63) < 1e-9,
               "an arc that is not there is on the first slot, at C4");
        check (a.waveUse == upic::Arc::waveAsOscillator
               && upic::exactlyEqual (a.modRate, 1.0) && upic::exactlyEqual (a.modDepth, 0.0),
               "an arc that is not there has no modulation");
        check (upic::exactlyEqual (a.pmRatio, 2.0) && upic::exactlyEqual (a.pmIndex, 1.5) && a.pmOps == 2,
               "an arc that is not there is a 2-operator modulator");
        check (a.stepDivisions == 0 && a.amplitudeTableId == -1
               && a.modulatorArcId == -1,
               "an arc that is not there is in the continuum, with no table and no modulator");
        check (a.channelId == 0 && a.space == 0 && a.pitchMode == -1
               && ! a.reversed,
               "an arc that is not there is on the main channel, in the page's own space");
    }

    // --- the codec: a crafted file is clamped, not obeyed ------------------
    {
        const upic::Arc a = decode (juce::JSON::parse (
            "{\"id\":1,\"mode\":99,\"intensity\":5,\"sampleId\":0,\"pmOps\":9,"
            "\"addCount\":999,\"addRatioBase\":1e300,\"addRolloff\":-4,"
            "\"sp\":9,\"pitchMode\":9,\"waveUse\":9,\"modTarget\":9,"
            "\"modAlign\":9,\"channelId\":-5,\"ampTable\":-9,\"mod\":-9,"
            "\"sd\":200,\"refFreq\":1e300,"
            "\"points\":[{\"t\":-5,\"f\":1e300,\"i\":5}]}"));
        check (a.mode == 5,
               "an impossible mode is clamped to the last one");
        // The gap below the new mode is not a mode: a file that carries 4 keeps the
        // reading it had before the bank existed, because the engine has no branch
        // for 4 and would fall through to the oscillator.
        check (decode (juce::JSON::parse ("{\"mode\":4}")).mode == 3,
               "a file in the gap below the bank is read as the mode beside it");
        // The bank's ceiling is the one the voice is written against, so the row
        // reads the constant rather than repeating 64 - a second literal here would
        // pass while the two drifted apart.
        check (a.addCount == upic::additive::kMaxPartials
               && upic::exactlyEqual (a.addRatioBase, upic::additive::kRatioMax)
               && upic::exactlyEqual (a.addRolloff, upic::additive::kRolloffMin),
               "an impossible bank is clamped to the ceiling the voice owns",
               juce::String (a.addCount) + ", " + juce::String (a.addRatioBase, 2)
               + ", " + juce::String (a.addRolloff, 2));
        // Normalise is the one bank switch whose absent value is true, so a file that
        // never heard of the bank must not silently become an unbounded one.
        check (a.addNormalise && ! a.addOddOnly,
               "a file that omits the bank's switches keeps the bank inside full scale");
        check (upic::exactlyEqual (a.intensity, 1.0f),
               "an out-of-range intensity is clamped");
        check (a.sampleId == 1,
               "a sample slot below the first is clamped");
        check (a.pmOps == 4,
               "an impossible operator count is clamped");
        check (a.space == 3 && a.pitchMode == 2,
               "an impossible space or override is clamped");
        check (a.waveUse == 2 && a.modTarget == 1 && a.modAlign == 1,
               "an impossible modulator setting is clamped");
        check (a.channelId == 0 && a.amplitudeTableId == -1
               && a.modulatorArcId == -1,
               "an impossible id is clamped to the range an id can have");
        check (a.stepDivisions == 99,
               "an impossible number of divisions is clamped");
        check (std::abs (a.refFreq - 4000.0) < 1e-9,
               "an out-of-range unison is clamped");
        check (a.points.size() == 1 && upic::exactlyEqual (a.points[0].t, 0.0)
               && upic::exactlyEqual (a.points[0].freq, upic::kMaxFreq) && upic::exactlyEqual (a.points[0].i, 1.0f),
               "an out-of-range point is clamped");
    }

    // --- the codec: the points are read in time order ---------------------
    {
        const upic::Arc a = decode (juce::JSON::parse (
            "{\"points\":[{\"t\":2,\"f\":440},{\"t\":0,\"f\":880},{\"t\":1,\"f\":220}]}"));
        check (a.points.size() == 3 && upic::exactlyEqual (a.points[0].t, 0.0)
               && upic::exactlyEqual (a.points[1].t, 1.0) && upic::exactlyEqual (a.points[2].t, 2.0),
               "the points are sorted by the time they are read");
    }

    // --- the codec: the file's shape ---------------------------------------
    // The keys are part of the file format: an old piece, a Python-written
    // piece and the v0.29 fixture all use them. A rename would be a silent
    // loss of everything a piece carries.
    {
        const auto plain = encode (upic::Arc());
        check (plain.hasProperty ("id") && plain.hasProperty ("points"),
               "the arc's identity and its points are always written");
        check (! plain.hasProperty ("sd") && ! plain.hasProperty ("ampTable")
               && ! plain.hasProperty ("mod"),
               "a default arc does not write the optional keys");
        check (! plain.hasProperty ("modTarget")
               && ! plain.hasProperty ("modArcDepth")
               && ! plain.hasProperty ("modAlign"),
               "a default arc does not write the modulator keys");
        check (! plain.hasProperty ("ch") && ! plain.hasProperty ("sp")
               && ! plain.hasProperty ("pitchMode")
               && ! plain.hasProperty ("reversed"),
               "a default arc does not write the channel, the space or the overrides");

        upic::Arc named;
        named.stepDivisions = 12; named.amplitudeTableId = 3;
        named.modulatorArcId = 4; named.modTarget = 1;
        named.modArcDepth = 0.25; named.modAlign = 1;
        named.channelId = 2; named.space = 3;
        named.pitchMode = 1; named.reversed = true;
        const auto full = encode (named);
        check (full.hasProperty ("sd") && full.hasProperty ("ampTable")
               && full.hasProperty ("mod"),
               "the discrete space, the table and the modulator keep their short keys");
        check (full.hasProperty ("modTarget") && full.hasProperty ("modArcDepth")
               && full.hasProperty ("modAlign"),
               "the modulator keeps its keys");
        check (full.hasProperty ("ch") && full.hasProperty ("sp"),
               "the channel and the frequency space keep their short keys");
        check (full.hasProperty ("pitchMode") && full.hasProperty ("reversed"),
               "the per-arc overrides keep their keys");

        // U9f: the bank travels under its own names, and only when the arc has one.
        // A default arc is the common case in every fixture and every hand-drawn
        // piece, so writing five keys for it would grow every file the host has.
        check (! plain.hasProperty ("addCount") && ! plain.hasProperty ("addRatioBase")
               && ! plain.hasProperty ("addRolloff") && ! plain.hasProperty ("addOddOnly")
               && ! plain.hasProperty ("addNormalise"),
               "a default arc does not write the bank");

        upic::Arc banked;
        banked.mode = 5; banked.addCount = 24; banked.addRatioBase = 2.76;
        banked.addRolloff = 1.25; banked.addOddOnly = true; banked.addNormalise = false;
        const auto bankVar = encode (banked);
        check (bankVar.hasProperty ("addCount") && bankVar.hasProperty ("addRatioBase")
               && bankVar.hasProperty ("addRolloff"),
               "a tuned bank writes its width, its base and its rolloff");
        // Both halves of the rule, because the block's gate and the switches' gates are
        // different conditions. A writer that emitted the switches every time it
        // emitted the numbers would pass the first half alone.
        const bool offDefaultWritten = bankVar.hasProperty ("addOddOnly")
                                       && bankVar.hasProperty ("addNormalise");
        upic::Arc switched;
        switched.mode = 5; switched.addCount = 12;
        const auto switchedVar = encode (switched);
        const bool atDefaultOmitted = switchedVar.hasProperty ("addCount")
                                      && ! switchedVar.hasProperty ("addOddOnly")
                                      && ! switchedVar.hasProperty ("addNormalise");
        check (offDefaultWritten && atDefaultOmitted,
               "a bank writes a switch only when it is off the default",
               juce::String (offDefaultWritten ? "both written " : "block written ")
               + (atDefaultOmitted ? "and neither at default" : "and a default switch kept"));
        const upic::Arc back = decode (bankVar);
        check (back.mode == 5 && back.addCount == 24 && back.addOddOnly
               && ! back.addNormalise
               && std::abs (back.addRatioBase - 2.76) < 1e-9
               && std::abs (back.addRolloff - 1.25) < 1e-9,
               "a tuned bank is written, read back and the same voice",
               juce::String (back.addCount) + " partials at "
               + juce::String (back.addRatioBase, 3));
        const upic::Arc again = decode (encode (back));
        check (again.addCount == back.addCount && again.addOddOnly == back.addOddOnly
               && again.addNormalise == back.addNormalise
               && std::abs (again.addRatioBase - back.addRatioBase) < 1e-9
               && std::abs (again.addRolloff - back.addRolloff) < 1e-9,
               "a bank survives a second save unchanged");

        upic::Arc plainPoint;
        plainPoint.points = { { 0.0, 440.0, 1.0f } };
        const auto plainPointsVar = encode (plainPoint).getProperty ("points", juce::var());
        const auto* points = plainPointsVar.getArray();
        check (points != nullptr && points->size() == 1,
               "the points are written as an array");
        if (points != nullptr && points->size() == 1)
        {
            check ((*points)[0].hasProperty ("t") && (*points)[0].hasProperty ("f"),
                   "a point keeps its short keys");
            check (! (*points)[0].hasProperty ("i"),
                   "the default pressure is not written");
        }

        upic::Arc pressedPoint;
        pressedPoint.points = { { 0.0, 440.0, 0.4f } };
        const auto pressedPointsVar = encode (pressedPoint).getProperty ("points", juce::var());
        const auto* pressed = pressedPointsVar.getArray();
        check (pressed != nullptr && pressed->size() == 1
               && (*pressed)[0].hasProperty ("i"),
               "a pressure that is not the default is written");
    }
}
