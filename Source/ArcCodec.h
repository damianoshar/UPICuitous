#pragma once

//==============================================================================
// R2.2: the arc's codec edge.
//
// The arc is the model's central type: the drawn pitch curve. It is data
// and rules - its points, its material, its settings, the four classical
// transformations of a drawn curve and the interpolation the engine reads
// per sample. It carried one thing that was neither: the file format.
// `juce::var toVar()` and `static Arc fromVar()` put JUCE's value types
// inside the class, and with them the JUCE umbrella header.
//
// The codec moves out of the class and becomes two free functions. The
// class keeps the data and the rules; this file keeps the edge where the
// domain meets JUCE's value types.
//
// The plan keeps the JUCE value types at the codec edge (R2): the piece
// format is JSON, and `juce::var` is the value type that carries it. What
// changes is which side of the edge the JUCE types live on - not the
// format itself.
//
// The bodies are the old members, body for body: the property names, their
// order and the clamps are the file format, and the suite
// (Source/SelfTestArc.cpp) pins them.
#include "ExactValue.h"
#include <JuceHeader.h>
#include <cstring>

#include "Arc.h"
#include "PhaseModulation.h"
#include "AdditiveVoice.h"
#include "GuerreroProvenanceIO.h"

namespace upic
{
    inline juce::var matrixPmToVar (const phase_modulation::Matrix& matrix)
    {
        juce::Array<juce::var> rows, outputs, ratios;
        for (size_t op = 0; op < phase_modulation::kMatrixOperators; ++op)
        {
            juce::Array<juce::var> row;
            for (float depth : matrix.depth[op])
                row.add ((double) depth);
            rows.add (juce::var (row));
            outputs.add ((double) matrix.output[op]);
            ratios.add ((double) matrix.ratio[op]);
        }
        auto value = juce::var (new juce::DynamicObject());
        value.getDynamicObject()->setProperty ("depth", rows);
        value.getDynamicObject()->setProperty ("output", outputs);
        value.getDynamicObject()->setProperty ("ratio", ratios);
        return value;
    }

    inline std::optional<phase_modulation::Matrix> matrixPmFromVar (const juce::var& value)
    {
        constexpr int count = (int) phase_modulation::kMatrixOperators;
        const auto depth = value.getProperty ("depth", {});
        const auto output = value.getProperty ("output", {});
        const auto ratio = value.getProperty ("ratio", {});
        if (depth.size() != count || output.size() != count || ratio.size() != count)
            return {};
        phase_modulation::Matrix matrix;
        const auto read = [] (const juce::var& item, double lo, double hi, float& field)
        {
            if (! (item.isInt() || item.isInt64() || item.isDouble()))
                return false;
            const double number = (double) item;
            if (! std::isfinite (number) || number < lo || number > hi)
                return false;
            field = (float) number;
            return true;
        };
        for (int op = 0; op < count; ++op)
        {
            const size_t index = (size_t) op;
            const auto row = depth[op];
            if (row.size() != count || ! read (output[op], 0, 1, matrix.output[index])
                || ! read (ratio[op], phase_modulation::kRatioMin,
                           phase_modulation::kRatioMax, matrix.ratio[index]))
                return {};
            for (int to = 0; to < count; ++to)
                if (! read (row[to], 0, phase_modulation::kIndexMax, matrix.depth[index][(size_t) to]))
                    return {};
        }
        return matrix;
    }

    inline void writeArcPmVoice (juce::DynamicObject& object, const Arc& a)
    {
        object.setProperty("pmRatio", a.pmRatio);
        object.setProperty("pmIndex", a.pmIndex);
        object.setProperty("pmIndexEnv", a.pmIndexEnv);
        object.setProperty("pmFeedback", a.pmFeedback);
        object.setProperty ("pmOps", a.pmOps); object.setProperty ("pmR2", a.pmR2); object.setProperty ("pmR3", a.pmR3);
        if (a.pmRouting > 0)
            object.setProperty ("pmRouting", a.pmRouting);
        if (a.pmMatrix)
            object.setProperty ("pmMatrix", matrixPmToVar (*a.pmMatrix));
        if (std::any_of (a.pmStageEnvelopes.begin(), a.pmStageEnvelopes.end(), [] (int id) { return id > 0; }))
        {
            juce::Array<juce::var> stageEnvelopes;
            for (const int id : a.pmStageEnvelopes)
                stageEnvelopes.add (id);
            object.setProperty ("pmStageEnvelopes", stageEnvelopes);
        }
        object.setProperty ("pmI2", a.pmI2); object.setProperty ("pmI3", a.pmI3);
        if (a.pmRouting > 0 || a.pmMatrix)
        {
            object.setProperty ("pmR4", a.pmR4);
            object.setProperty ("pmI4", a.pmI4);
        }
        if (std::any_of (a.pmLocal.begin(), a.pmLocal.end(), [] (const auto& c) { return ! c.empty(); }))
        {
            juce::Array<juce::var> definitions;
            for (const auto& curve : a.pmLocal)
            {
                juce::Array<juce::var> values;
                for (auto pt : curve) { values.add (pt.x); values.add (pt.y); }
                definitions.add (juce::var (values));
            }
            object.setProperty ("pmLocal", definitions);
        }
    }

    inline void readArcPmVoice (const juce::var& v, Arc& a)
    {
        a.pmRatio    = limits::clampFinite((double) v.getProperty("pmRatio", 2.0), 0.25, 16.0);
        a.pmIndex    = limits::clampFinite((double) v.getProperty("pmIndex", 1.5), 0.0, 100.0);
        a.pmIndexEnv = (int)    v.getProperty("pmIndexEnv", 0);
        a.pmFeedback  = limits::clampFinite((double) v.getProperty("pmFeedback", 0.0), -1.0, 1.0);
        a.pmOps = juce::jlimit (2, 4, (int) v.getProperty ("pmOps", 2));
        const int routing = (int) v.getProperty ("pmRouting", 0);
        a.pmLocal = {};
        const auto local = v.getProperty ("pmLocal", {});
        if (local.isArray() && local.size() == (int) a.pmLocal.size())
            for (int op = 0; op < local.size(); ++op)
            {
                const auto curve = local[op];
                if (! curve.isArray() || curve.size() < 4 || curve.size() % 2 != 0
                    || curve.size() > 2 * limits::kMaxPointsPerEnvelope) continue;
                auto& points = a.pmLocal[(size_t) op];
                for (int j = 0; j < curve.size(); j += 2)
                {
                    const auto valid = [] (const juce::var& n)
                    {
                        return (n.isDouble() || n.isInt() || n.isInt64()) && (double) n >= 0.0 && (double) n <= 1.0;
                    };
                    if (! valid (curve[j]) || ! valid (curve[j+1])
                        || (! points.empty() && (float) curve[j] < points.back().x))
                    {
                        points.clear();
                        break;
                    }
                    points.push_back ({ (float) curve[j], (float) curve[j+1] });
                }
            }
        a.pmRouting = 0;
        a.pmStageEnvelopes.fill (0);
        a.pmMatrix = matrixPmFromVar (v.getProperty ("pmMatrix", {}));
        if (phase_modulation::routingForId (routing) != nullptr
            || (routing == phase_modulation::kMatrixRoutingId && a.pmMatrix))
            a.pmRouting = routing;
        const auto stageEnvelopes = v.getProperty ("pmStageEnvelopes", {});
        if (const auto* entries = stageEnvelopes.getArray())
            for (int i = 0; i < std::min (entries->size(), 4); ++i)
                a.pmStageEnvelopes[(size_t) i] = juce::jlimit (0, limits::kMaxItemId, (int) (*entries)[i]);
        a.pmR2  = limits::clampFinite((double) v.getProperty ("pmR2", 2.0), 0.25, 16.0);  a.pmR3 = limits::clampFinite((double) v.getProperty ("pmR3", 3.0), 0.25, 16.0);
        a.pmR4 = ! a.pmRouting && ! a.pmMatrix ? 5.0 : limits::clampFinite((double) v.getProperty ("pmR4", 5.0), 0.25, 16.0);
        a.pmI2  = limits::clampFinite((double) v.getProperty ("pmI2", 1.0), 0.0, 100.0);  a.pmI3 = limits::clampFinite((double) v.getProperty ("pmI3", 1.0), 0.0, 100.0);
        a.pmI4 = ! a.pmRouting && ! a.pmMatrix ? 1.0 : limits::clampFinite((double) v.getProperty ("pmI4", 1.0), 0.0, 100.0);
    }

    inline double legacyPointTime (double seconds)
    {
        return juce::JSON::toString (juce::var (seconds)).getDoubleValue();
    }

    // The arc as a piece file carries it: its identity, its material, its
    // settings and its points. The optional keys are left out when they
    // are the defaults, so a plain piece stays as small as it was.
    inline juce::var arcToVar (const Arc& a)
    {
        auto* o = new juce::DynamicObject();
        o->setProperty("id", a.id); o->setProperty("waveformId", a.waveformId);
        o->setProperty("envelopeId", a.envelopeId); o->setProperty("intensity", a.intensity);
        o->setProperty("muted", a.muted);
        o->setProperty("mode", a.mode);
        writeArcPmVoice (*o, a);
        // U9f: the additive bank. Written only when the arc carries one, so a piece
        // with no bank stays byte-for-byte as compact as it was before mode 5.
        if (a.addCount > 0 || a.addOddOnly || ! a.addNormalise)
        {
            o->setProperty ("addCount", a.addCount);
            o->setProperty ("addRatioBase", a.addRatioBase);
            o->setProperty ("addRolloff", a.addRolloff);
            if (a.addOddOnly) o->setProperty ("addOddOnly", true);
            if (! a.addNormalise) o->setProperty ("addNormalise", false);
        }
        o->setProperty("sampleId", a.sampleId);
        o->setProperty("refFreq", a.refFreq);
        // v1.31 (U1): the polyagogy settings travel with the piece
        o->setProperty("waveUse", a.waveUse);
        o->setProperty("modRate", a.modRate);
        if (a.colour) o->setProperty ("colour", (juce::int64) *a.colour);
        o->setProperty("modDepth", a.modDepth);
        // v1.32: the discrete frequency space travels with the piece
        if (a.stepDivisions > 0) o->setProperty("sd", a.stepDivisions);
        const int interpolation = juce::jlimit ((int) Arc::linear, (int) Arc::monotone, a.interp);
        if (interpolation != Arc::linear) o->setProperty ("interp", interpolation);
        if (a.amplitudeTableId >= 0) o->setProperty ("ampTable", a.amplitudeTableId);
        if (a.modulatorArcId >= 0) o->setProperty ("mod", a.modulatorArcId);
        if (a.modTarget != 0) o->setProperty ("modTarget", a.modTarget);
        if (std::abs (a.modArcDepth - 0.5) > 1e-9) o->setProperty ("modArcDepth", a.modArcDepth);
        if (a.modAlign != 0) o->setProperty ("modAlign", a.modAlign);
        if (a.channelId > 0) o->setProperty ("ch", a.channelId);
        // v1.33: the frequency space the arc is played in
        if (a.space != 0) o->setProperty("sp", a.space);
        // v1.33.4 (H7): the per-arc overrides change the sound, so they
        // travel with the piece (and with the host state)
        if (a.pitchMode >= 0) o->setProperty("pitchMode", a.pitchMode);
        if (a.reversed) o->setProperty("reversed", true);
        // Guerrero provenance is absent on ordinary hand-drawn arcs.
        if (a.hasGuerrero) o->setProperty ("guerrero", guerreroio::toVar (a.guerrero));
        // P0.1g: the document the arc was projected from. It is what tells a
        // fresh projection from a stale one, so it has to travel with the arc.
        if (a.documentBinding.bound)
            o->setProperty ("guerreroDoc", guerreroio::bindingToVar (a.documentBinding));
        juce::Array<juce::var> arr;
        for (auto& p : a.points)
        {
            auto* po = new juce::DynamicObject();
            po->setProperty("t", p.t); po->setProperty("f", p.freq);
            // Keep the numeric field for legacy readers. A fractional time
            // can cross a sample boundary in JUCE's decimal JSON formatter.
            if (std::isfinite (p.t) && ! upic::exactlyEqual (p.t, std::floor (p.t)) && ! upic::exactlyEqual (legacyPointTime (p.t), p.t))
            {
                juce::int64 bits;
                static_assert (sizeof bits == sizeof p.t);
                std::memcpy (&bits, &p.t, sizeof bits);
                po->setProperty ("tExact", juce::String::toHexString (bits));
            }
            if (! upic::exactlyEqual (p.i, 1.0f)) po->setProperty("i", p.i); // omit default (keeps files compact)
            arr.add(juce::var(po));
        }
        o->setProperty("points", arr);
        return juce::var(o);
    }

    // The arc as a piece file carries it, read back. A file is untrusted
    // input: every number is clamped against the model's limits, and the
    // points come back in the order the engine reads them in.
    inline Arc arcFromVar (const juce::var& v)
    {
        Arc a;
        a.id = (int) v.getProperty("id", 0);
        a.waveformId = (int) v.getProperty("waveformId", 0);
        a.envelopeId = (int) v.getProperty("envelopeId", 0);
        a.intensity = limits::clampIntensity((float)(double) v.getProperty("intensity", 0.8));
        a.muted = (bool) v.getProperty("muted", false);
        // absent in old / Python-written files -> oscillator mode, as before.
        // U9f: the ceiling moves to 5 with the additive bank, and the row
        // "an impossible mode is clamped to the last one" moves with it - a bound
        // raised without that row is a bound the suite no longer reads.
        a.mode = juce::jlimit(0, 5, (int) v.getProperty("mode", 0));
        // 4 is the gap: GENDYN lives on the host material's mode, never on an arc,
        // and the engine has no mode-4 branch. A file that says 4 used to read as PM
        // through the old ceiling, and it still does - otherwise the raise to 5 would
        // quietly turn those arcs into oscillators.
        if (a.mode == 4) a.mode = 3;
        // The bank's own numbers come through the same door the header uses: the
        // count stops at Pape's figure, the base at the ratio ceiling, and a
        // negative rolloff is not a filter, it is a file that meant something else.
        a.addCount     = juce::jlimit (0, additive::kMaxPartials,
                                       (int) v.getProperty ("addCount", 0));
        a.addRatioBase = limits::clampFinite ((double) v.getProperty ("addRatioBase", 1.0),
                                              additive::kRatioMin, additive::kRatioMax);
        a.addRolloff   = limits::clampFinite ((double) v.getProperty ("addRolloff", 0.5),
                                              additive::kRolloffMin, additive::kRolloffMax);
        a.addOddOnly   = (bool) v.getProperty ("addOddOnly", false);
        a.addNormalise = (bool) v.getProperty ("addNormalise", true);
        readArcPmVoice (v, a);
        a.sampleId = juce::jlimit(1, kMaxSampleSlots, (int) v.getProperty("sampleId", 1));
        a.refFreq = limits::clampFinite((double) v.getProperty("refFreq", 261.63), 20.0, 4000.0);
        // v1.31 (U1): the polyagogy settings (absent in older pieces ->
        // the classic oscillator)
        a.waveUse = juce::jlimit (0, 2, (int) v.getProperty ("waveUse", 0));
        const auto colour = v.getProperty ("colour", juce::var {});
        if ((colour.isInt() || colour.isInt64()) && (juce::int64) colour >= 0
            && (juce::int64) colour <= std::numeric_limits<std::uint32_t>::max())
            a.colour = (std::uint32_t) (juce::int64) colour;
        a.modRate  = limits::clampFinite ((double) v.getProperty ("modRate", 1.0), 0.01, 100.0);
        a.modDepth = limits::clampFinite ((double) v.getProperty ("modDepth", 0.0), 0.0, 1.0);
        // v1.32: the discrete frequency space (absent in older pieces ->
        // the continuum)
        a.stepDivisions = juce::jlimit (0, 99, (int) v.getProperty ("sd", 0));
        a.interp = (int) limits::clampFinite ((double) v.getProperty ("interp", 0),
                                              (double) Arc::linear, (double) Arc::monotone);
        a.amplitudeTableId = juce::jlimit (-1, limits::kMaxItemId,
                                        (int) v.getProperty ("ampTable", -1));
        a.modulatorArcId = juce::jlimit (-1, limits::kMaxItemId,
                                       (int) v.getProperty ("mod", -1));
        a.modTarget = juce::jlimit (0, 1, (int) v.getProperty ("modTarget", 0));
        a.modArcDepth = limits::clampFinite ((double) v.getProperty ("modArcDepth", 0.5), 0.0, 1.0);
        a.modAlign = juce::jlimit (0, 1, (int) v.getProperty ("modAlign", 0));
        a.channelId = juce::jlimit (0, limits::kMaxItemId, (int) v.getProperty ("ch", 0));
        // v1.33: the frequency space (absent in older pieces -> the
        // page's own range, which is the identity)
        a.space = juce::jlimit (0, 3, (int) v.getProperty ("sp", 0));
        // v1.33.4 (H7): the per-arc overrides (absent in older pieces ->
        // follow the tab's setting, play forward)
        a.pitchMode = juce::jlimit (-1, 2, (int) v.getProperty ("pitchMode", -1));
        a.reversed = (bool) v.getProperty ("reversed", false);
        if (v.hasProperty ("guerrero"))
        {
            a.hasGuerrero = true;
            a.guerrero = guerreroio::fromVar (v.getProperty ("guerrero", juce::var()));
        }
        // P0.1g: the document the arc was projected from (absent on an arc
        // that was not projected from a document).
        if (v.hasProperty ("guerreroDoc"))
            a.documentBinding = guerreroio::bindingFromVar (
                v.getProperty ("guerreroDoc", juce::var()));
        if (auto* arr = v.getProperty("points", juce::var()).getArray())
            for (auto& pv : *arr)
            {
                if ((int) a.points.size() >= limits::kMaxPointsPerArc) break;
                upic::ArcPoint pt;
                pt.t = limits::clampFinite((double) pv.getProperty("t", 0), 0.0, kMaxPageSeconds);
                if (pv.hasProperty ("tExact") && pv.hasProperty ("t"))
                {
                    const auto hex = pv.getProperty ("tExact", {}).toString();
                    if (hex.length() <= 16 && hex.isNotEmpty() && hex.containsOnly ("0123456789abcdefABCDEF"))
                    {
                        const auto bits = hex.getHexValue64();
                        double exact;
                        std::memcpy (&exact, &bits, sizeof exact);
                        // Ignore stale precision data if an external editor changed t.
                        if (std::isfinite (exact) && exact >= 0.0 && exact <= kMaxPageSeconds
                            && (upic::exactlyEqual (exact, pt.t) || upic::exactlyEqual (legacyPointTime (exact), pt.t)))
                            pt.t = exact;
                    }
                }
                pt.freq = limits::clampFinite((double) pv.getProperty("f", 440), kMinFreq, kMaxFreq);
                pt.i = limits::clampIntensity((float)(double) pv.getProperty("i", 1.0));
                a.points.push_back(pt);
            }
        // stable: a staircase's corners share a time, and their order is
        // the direction of the jump
        std::stable_sort(a.points.begin(), a.points.end(), [](auto& x, auto& y){ return x.t < y.t; });

        // Verify stored Guerrero geometry after loading and sorting the points.
        // Older records used exact-bit hashes; upgrade them only after a match.
        if (a.hasGuerrero && a.guerrero.hasFingerprint)
        {
            const bool exactBits = (a.guerrero.fingerprintAlgorithm == Arc::kFingerprintExactBits);
            const auto current = exactBits ? Arc::geometryFingerprintLegacy (a.points)
                                           : Arc::geometryFingerprint (a.points);
            if (current == a.guerrero.geometryHash
                && (int) a.points.size() == a.guerrero.pointCount)
            {
                if (exactBits)
                {
                    a.guerrero.geometryHash = Arc::geometryFingerprint (a.points);
                    a.guerrero.fingerprintAlgorithm = Arc::kFingerprintQuantised;
                }
            }
            else
            {
                a.guerrero.geometryEdited = true;
            }
        }
        return a;
    }
}
