#pragma once

// R2.2: no JUCE header. The arc is the model's central type, and it is
// data and rules - the points, the material, the settings, the four
// classical transformations and the interpolation the engine reads per
// sample. The file format is not part of it: the codec lives at the edge
// (Source/ArcCodec.h), where the JUCE value types are kept.
#include "ExactValue.h"
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <limits>
#include <vector>
#include <optional>
#include "PmMatrix.h"

#include "PieceLimits.h"
#include "UpicConstants.h"
#include "UpicMath.h"
#include "GuerreroImport.h"

namespace upic
{
    //---------------- Arc (pitch curve on a page) ----------------
    // i = pen-pressure intensity multiplier for this point (0..1, 1 = no
    // pressure data). Playback interpolates it along the arc.
    struct ArcPoint
    {
        double t = 0.0; double freq = 440.0; float i = 1.0f;
        bool operator== (const ArcPoint& other) const
        { return upic::exactlyEqual (t, other.t) && upic::exactlyEqual (freq, other.freq) && upic::exactlyEqual (i, other.i); }
    };

    struct Arc
    {
        int id = 0;
        std::optional<std::uint32_t> colour;
        int waveformId = 0;
        int envelopeId = 0;
        float intensity = 0.8f; // 0..1
        bool muted = false;
        int mode = 0;            // 0 = osc (wavetable), 1 = sample varispeed, 2 = live input, 3 = PM (2-op phase mod), 5 = additive bank
        int sampleId = 1;        // which sample slot to shift (mode 1)
        double refFreq = 261.63; // base pitch of the material / unison (mode 1/2)
        std::vector<ArcPoint> points; // sorted by t
        // v1.21 (wave 19): the per-arc overrides of the arc list panel.
        // pitchMode: -1 = follow the tab's setting, 0..2 = this arc's
        // algorithm (varispeed / granular / vocoder for a sample, granular /
        // tape / vocoder for the live input).
        // reversed: this LIVE arc plays the microphone backwards (the mic is
        // shared, so the direction belongs to the arc; a sample's direction
        // belongs to its slot).
        // v1.33.4 (H7): both change the sound, so they travel with the piece
        // and with the host state (they used to be dropped on save, so a
        // reopened piece or session sounded different).
        int pitchMode = -1;
        bool reversed = false;

        //---------------- the polyagogy (U1) ----------------
        // The real UPIC's central idea: "once a line or curve has been
        // drawn, nothing is really decided about its interpretation as a
        // signal". The curve could be the carrier's timbre AND a control
        // signal at the same time - an amplitude LFO (envelope shaping) or a
        // frequency LFO (a fixed pitch or a glissando), read at its own rate.
        //
        // Here the modulating curve is the arc's OWN wave: the same drawn
        // curve that makes the sound also shapes it. waveUse says what it
        // does besides being the wavetable.
        enum WaveUse
        {
            waveAsOscillator = 0,   // only the timbre (the classic case)
            waveAlsoAmplitude = 1,  // and an amplitude LFO
            waveAlsoFrequency = 2   // and a frequency LFO
        };
        int    waveUse = waveAsOscillator;
        double modRate  = 1.0;    // the LFO's rate, in cycles per second
        double modDepth = 0.0;    // 0..1 - how deep the modulation goes
        double pmRatio = 2.0;        // PM: modulator / carrier
        double pmIndex = 1.5;        // PM: peak modulation index
        int    pmIndexEnv = 0;       // PM: envelope shaping the index (0 = flat)
        double pmFeedback = 0.0;     // PM: feedback coefficient (0..1)
        int    pmOps = 2;          // PM: 2 or 4 operators
        double pmR2 = 2.0, pmR3 = 3.0, pmR4 = 5.0;  // PM: extended modulator ratios
        double pmI2 = 1.0, pmI3 = 1.0, pmI4 = 1.0;  // PM: extended stage indices
        int pmRouting = 0; // zero keeps the legacy serial voice
        std::array<int, 4> pmStageEnvelopes {}; // zero inherits the shared index envelope
        std::optional<phase_modulation::Matrix> pmMatrix;
        // A nonempty local curve is owned by this operator, independent
        // of the document's shared envelope bank. Index 0 is the carrier.
        struct PmPoint
        {
            float x, y;
            bool operator== (const PmPoint& p) const noexcept { return upic::exactlyEqual (x, p.x) && upic::exactlyEqual (y, p.y); }
        };
        std::array<std::vector<PmPoint>, 5> pmLocal;

        float localPmGain (size_t op, float life, SegmentCursor& cursor) const noexcept
        {
            const auto& curve = pmLocal[op];
            if (curve.empty()) return 1.0f;
            if (life <= curve.front().x) return curve.front().y;
            if (life >= curve.back().x) return curve.back().y;
            const auto i = followSegment (curve, life, [] (const PmPoint& p) { return p.x; }, cursor);
            const auto& left = curve[i - 1];
            const auto& right = curve[i];
            if (right.x <= left.x) return right.y;
            return left.y + (right.y - left.y) * ((life - left.x) / (right.x - left.x));
        }

        //---------------- the additive bank (U9, mode 5) ----------------
        // The machine's other oscillator kind was additive: "on the order of 64
        // oscillators per page" (Pape, "Xenakis's UPIC", CJ 15(1) 1991, p.191) -
        // one witness for the figure, and a per-page count borrowed here as a
        // per-bank ceiling. The arc carries the bank's shape rather than
        // sixty-four stored triples, because that is the rule the named banks in
        // AdditiveVoice.h already apply; addCount is the growable half and stops
        // at that ceiling. No panel draws one and no file format carries one yet -
        // the backlog's U9e records what a fifth mode still has to move.
        int    addCount = 0;         // partials, 0..64 (0 = an empty, silent bank)
        double addRatioBase = 1.0;   // partial k sits at addRatioBase * (k + 1), or * (2k + 1)
        double addRolloff = 0.5;     // amplitude falls as 1 / (1 + addRolloff * k)
        bool   addOddOnly = false;   // the square-wave series rather than the sawtooth's
        bool   addNormalise = true;  // keep a wide bank inside full scale

        //---------------- the discrete frequency space (v1.32) ----------------
        // The UPIC's frequency space could be "non-discrete" - the
        // continuum, where a diagonal line is a glissando - or "discrete",
        // with equal temperaments of 1..99 divisions per octave: "the same
        // diagonal arc would then sound like discrete steps in a defined
        // temperament" (Brigitte Robindoré, in "From Xenakis's UPIC to
        // Graphic Notation Today", Hatje Cantz 2024).
        //
        // The sieve (above) snaps the DRAWN points; this steps the SOUND.
        // The line on the canvas stays a smooth curve, but the pitch that
        // plays moves through a temperament, so a glissando becomes a
        // staircase of discrete steps - the "tempered discontinuum".
        //
        // 0 = the continuum (continuous, the default); 1..99 = the number
        // of equal divisions per octave the pitch is moved through.
        int stepDivisions = 0;

        enum Interpolation { linear = 0, smooth = 1, stepped = 2, monotone = 3 };
        int interp = linear; // time/log2 pitch; pressure continues to interpolate linearly

        // WP2: the amplitude conversion table this arc plays through. -1 is
        // "the envelope as it is"; otherwise the envelope's output (0..1) is
        // read as the input of the table, and the table's output is the
        // level. The envelope keeps its shape: the table only maps it.
        int amplitudeTableId = -1;

        // WP5: an independent modulating arc on the same page. The modulator
        // is a drawn arc like any other; its contour (pitch target) or its
        // envelope (amplitude target) drives this arc. modAlign: 0 = the
        // page's absolute time, 1 = the modulator starts with the carrier.
        int    modulatorArcId = -1;
        int    modTarget = 0;     // 0 = pitch, 1 = amplitude
        double modArcDepth = 0.5; // 0..1
        int    modAlign = 0;      // 0 = absolute, 1 = carrier start

        // WP6: the mixer channel (0 = the implicit main channel).
        int channelId = 0;



        //---------------- the frequency space (v1.33) ----------------
        // Which of the page's four spaces this arc is played in (0..3).
        // The UPIC assigned a table to an arc "the same way as one would
        // assign the waveform or envelope to it"; the space itself is the
        // page's, the name is the arc's.
        int space = 0;

        //---------------- Guerrero provenance (optional) ----------------
        // Present only on arcs created by the Guerrero engine. The model type
        // remains JUCE-free; serialization lives in ArcCodec.h.
        bool hasGuerrero = false;
        GuerreroProvenance guerrero;

        //---------------- Guerrero document binding (P0.1g) ----------------
        // The canonical document this arc was projected from. It is what
        // tells a fresh projection from a stale one, and it has to survive a
        // save: a piece that is closed and opened again must still know
        // which document its arcs came from.
        GuerreroDocumentBinding documentBinding;

        bool operator== (const Arc& other) const
        {
            return id == other.id && colour == other.colour && waveformId == other.waveformId
                && envelopeId == other.envelopeId && upic::exactlyEqual (intensity, other.intensity)
                && muted == other.muted && mode == other.mode
                && sampleId == other.sampleId && upic::exactlyEqual (refFreq, other.refFreq)
                && points == other.points && pitchMode == other.pitchMode
                && reversed == other.reversed && waveUse == other.waveUse
                && upic::exactlyEqual (modRate, other.modRate) && upic::exactlyEqual (modDepth, other.modDepth)
                && upic::exactlyEqual (pmRatio, other.pmRatio) && upic::exactlyEqual (pmIndex, other.pmIndex)
                && pmIndexEnv == other.pmIndexEnv && upic::exactlyEqual (pmFeedback, other.pmFeedback)
                && pmOps == other.pmOps && upic::exactlyEqual (pmR2, other.pmR2) && upic::exactlyEqual (pmR3, other.pmR3)
                && upic::exactlyEqual (pmI2, other.pmI2) && upic::exactlyEqual (pmI3, other.pmI3)
                && upic::exactlyEqual (pmR4, other.pmR4) && upic::exactlyEqual (pmI4, other.pmI4) && pmRouting == other.pmRouting
                && pmMatrix == other.pmMatrix && pmStageEnvelopes == other.pmStageEnvelopes
                && pmLocal == other.pmLocal
                && addCount == other.addCount && upic::exactlyEqual (addRatioBase, other.addRatioBase)
                && upic::exactlyEqual (addRolloff, other.addRolloff) && addOddOnly == other.addOddOnly
                && addNormalise == other.addNormalise
                && stepDivisions == other.stepDivisions && interp == other.interp && amplitudeTableId == other.amplitudeTableId
                && modulatorArcId == other.modulatorArcId && modTarget == other.modTarget
                && upic::exactlyEqual (modArcDepth, other.modArcDepth) && modAlign == other.modAlign
                && channelId == other.channelId && space == other.space
                && hasGuerrero == other.hasGuerrero && guerrero == other.guerrero
                && documentBinding == other.documentBinding;
        }

        // Fingerprints use a quantised representation because JSON's 15-digit
        // round-trip can change low floating-point bits without editing geometry.
        static uint64_t geometryFingerprint (const std::vector<ArcPoint>& pts)
        {
            uint64_t h = 1469598103934665603ULL;
            auto mix = [&h] (uint64_t v)
            {
                for (int i = 0; i < 8; ++i)
                {
                    h ^= (v & 0xffu);
                    h *= 1099511628211ULL;
                    v >>= 8;
                }
            };
            auto quantise = [] (double v) -> uint64_t
            {
                return (uint64_t) (long long) std::llround (v * 1000000.0);
            };
            for (const auto& p : pts)
            {
                mix (quantise (p.t));
                mix (quantise (p.freq));
                mix (quantise ((double) p.i));
            }
            return h;
        }

        static constexpr int kFingerprintExactBits = 1;
        static constexpr int kFingerprintQuantised = 2;

        static uint64_t geometryFingerprintLegacy (const std::vector<ArcPoint>& pts)
        {
            uint64_t h = 1469598103934665603ULL;
            auto mix = [&h] (uint64_t v)
            {
                for (int i = 0; i < 8; ++i)
                {
                    h ^= (v & 0xffu);
                    h *= 1099511628211ULL;
                    v >>= 8;
                }
            };
            for (const auto& p : pts)
            {
                uint64_t tBits = 0, fBits = 0;
                uint32_t iBits = 0;
                std::memcpy (&tBits, &p.t, sizeof (tBits));
                std::memcpy (&fBits, &p.freq, sizeof (fBits));
                std::memcpy (&iBits, &p.i, sizeof (iBits));
                mix (tBits);
                mix (fBits);
                mix ((uint64_t) iBits);
            }
            return h;
        }

        double startTime() const { return points.empty() ? 0 : points.front().t; }
        double endTime()   const { return points.empty() ? 0 : points.back().t; }

        //---------------- the UPIC's drawn-curve transformations -------------
        // The real UPIC could transpose, reverse and invert a composition
        // (v1.31 / U3). The reverse already exists - the Rev box, the
        // global Rev and the slot Rev are the time mirror. These two are
        // the pitch ones, and they work on the drawn curve, which is where
        // the music lives.
        //
        // Transposing moves every drawn pitch by a number of semitones.
        // The material's unison (refFreq) stays where it is, so the arc
        // moves relative to the grid - which is what transposing a score
        // means. In all three tabs the stored frequency is the absolute
        // pitch the arc plays (the sample and live ratios are derived from
        // it), so one operation covers them.
        void transpose (double semitones)
        {
            if (upic::exactlyEqual (semitones, 0.0) || points.empty()) return;
            const double factor = std::pow (2.0, semitones / 12.0);
            for (auto& p : points)
                p.freq = limits::clampFinite (p.freq * factor, kMinFreq, kMaxFreq);
        }

        // Inverting mirrors the pitch contour about the arc's own centre
        // (the geometric mean of its pitches). The canvas is log-pitch, so
        // this is exactly what flipping the drawing upside down does, and
        // it is its own inverse: inverting twice gives the arc back.
        void invertPitch()
        {
            if (points.size() < 2) return;
            double sumLog = 0.0;
            for (auto& p : points) sumLog += std::log2 (std::max (1.0, p.freq));
            const double centre = std::pow (2.0, sumLog / (double) points.size());
            for (auto& p : points)
                p.freq = limits::clampFinite (centre * centre / p.freq, kMinFreq, kMaxFreq);
        }

        // Retrograde: the time mirror, the other half of the classical
        // transformation family. The contour is mirrored about the arc's
        // own time centre and the points are reversed, so the curve reads
        // backwards inside its own span (a rising line becomes a falling
        // one). It is its own inverse.
        void retrograde()
        {
            if (points.size() < 2) return;
            const double centre = (points.front().t + points.back().t) * 0.5;
            for (auto& p : points) p.t = centre - (p.t - centre);
            std::reverse (points.begin(), points.end());
            for (auto& p : points) p.t = limits::clampFinite (p.t, 0.0, kMaxPageSeconds);
        }

        // Augmentation / diminution: the time scale. The contour is
        // stretched (factor > 1) or compressed (factor < 1) from the arc's
        // own start - the same shape, played slower or faster. Scaling
        // from the start (not from the centre) keeps the arc in the page
        // and is the classic form: the phrase begins when it began and
        // takes longer.
        void scaleTime (double factor)
        {
            if (points.size() < 2 || ! (factor > 0.0) || ! std::isfinite (factor)) return;
            const double t0 = points.front().t;
            for (auto& p : points)
                p.t = limits::clampFinite (t0 + (p.t - t0) * factor,
                                           0.0, kMaxPageSeconds);
        }

        // v1.33.4 (U6-C): the cursor for the arc's own lookups. It follows
        // the segment as the time moves and keeps the segment's endpoints -
        // and their log2, which the pitch interpolation needs - so the
        // per-sample work is a lerp instead of a binary search plus two
        // log2 calls.
        struct PitchCursor
        {
            SegmentCursor seg;
            size_t cachedIndex = (size_t) -1;  // the segment the cache is for
            double t0 = 0.0, t1 = 0.0;
            double l0 = 0.0, l1 = 0.0;         // the log2 of the endpoints
            double tangent0 = 0.0, tangent1 = 0.0; // cubic slopes scaled to the segment duration
            float  i0 = 1.0f, i1 = 1.0f;        // the endpoints' pressure
        };

    private:
        // PCHIP uses a duration-weighted harmonic mean at interior knots.
        // On a change of direction or a flat segment the tangent is zero.
        static double pchipInterior (double leftDuration, double rightDuration, double leftSlope, double rightSlope)
        {
            if (upic::exactlyEqual (leftSlope, 0.0) || upic::exactlyEqual (rightSlope, 0.0) || (leftSlope < 0.0) != (rightSlope < 0.0)) return 0.0;
            const double leftWeight = 2.0 * rightDuration + leftDuration;
            const double rightWeight = rightDuration + 2.0 * leftDuration;
            return (leftWeight + rightWeight) / (leftWeight / leftSlope + rightWeight / rightSlope);
        }

        static double pchipEndpoint (double duration, double neighbourDuration, double slope, double neighbourSlope)
        {
            if (upic::exactlyEqual (slope, 0.0)) return 0.0;
            const double tangent = slope + duration / (duration + neighbourDuration) * (slope - neighbourSlope);
            if ((tangent < 0.0) != (slope < 0.0)) return 0.0;
            return std::abs (tangent) > 3.0 * std::abs (slope) ? 3.0 * slope : tangent;
        }

        void cachePitchTangents (size_t left, size_t right, PitchCursor& c) const
        {
            const double duration = c.t1 - c.t0;
            const double delta = c.l1 - c.l0;
            c.tangent0 = c.tangent1 = delta;
            if (duration <= 1e-12) return;
            const double beforeDuration = left > 0 ? c.t0 - points[left - 1].t : 0.0;
            const double afterDuration = right + 1 < points.size() ? points[right + 1].t - c.t1 : 0.0;
            const bool hasBefore = beforeDuration > 1e-12;
            const bool hasAfter = afterDuration > 1e-12;
            const double beforeLog = hasBefore ? std::log2 (std::max (kMinFreq, points[left - 1].freq)) : c.l0;
            const double afterLog = hasAfter ? std::log2 (std::max (kMinFreq, points[right + 1].freq)) : c.l1;

            if (interp == smooth)
            {
                // Nonuniform Catmull-Rom: the slope of the chord through
                // the surrounding knots. Repeated times split the spline.
                if (hasBefore) c.tangent0 = (c.l1 - beforeLog) * (duration / (beforeDuration + duration));
                if (hasAfter) c.tangent1 = (afterLog - c.l0) * (duration / (duration + afterDuration));
                return;
            }

            const double slope = delta / duration;
            const double beforeSlope = hasBefore ? (c.l0 - beforeLog) / beforeDuration : slope;
            const double afterSlope = hasAfter ? (afterLog - c.l1) / afterDuration : slope;
            if (hasBefore)
                c.tangent0 = duration * pchipInterior (beforeDuration, duration, beforeSlope, slope);
            else if (hasAfter)
                c.tangent0 = duration * pchipEndpoint (duration, afterDuration, slope, afterSlope);
            if (hasAfter)
                c.tangent1 = duration * pchipInterior (duration, afterDuration, slope, afterSlope);
            else if (hasBefore)
                c.tangent1 = duration * pchipEndpoint (duration, beforeDuration, slope, beforeSlope);
        }

    public:
        // Moves the cursor to the segment that holds t and refreshes the
        // cached endpoints (they only change when the cursor moves).
        void seekCursor (double t, PitchCursor& c) const
        {
            const size_t i = followSegment (points, t,
                                           [] (const ArcPoint& p) { return p.t; },
                                           c.seg);
            if (i == c.cachedIndex) return;
            c.cachedIndex = i;
            if (i == 0 || i >= points.size()) return;   // guarded by the callers
            const size_t i0 = i - 1, i1 = i;
            c.t0 = points[i0].t; c.t1 = points[i1].t;
            c.l0 = std::log2 (std::max (1.0, points[i0].freq));
            c.l1 = std::log2 (std::max (1.0, points[i1].freq));
            c.i0 = points[i0].i;   c.i1 = points[i1].i;
            if (interp == smooth || interp == monotone)
            {
                // Match sub-Hz control points exactly in the new modes.
                // Keep the legacy 1 Hz interpolation floor for Linear.
                if (points[i0].freq < 1.0) c.l0 = std::log2 (std::max (kMinFreq, points[i0].freq));
                if (points[i1].freq < 1.0) c.l1 = std::log2 (std::max (kMinFreq, points[i1].freq));
                cachePitchTangents (i0, i1, c);
            }
        }

        // log-domain interpolation so glissandi sound linear in pitch
        double freqAt(double t) const
        {
            PitchCursor c;
            return freqAt (t, c);
        }
        // v1.33.4 (U6-C): the cursor-based pitch. The caller walks the
        // samples in order, so the cursor can follow the segment instead of
        // searching for it again for every sample.
        double freqAt(double t, PitchCursor& c) const
        {
            if (points.empty()) return 440.0;
            if (t <= points.front().t) return points.front().freq;
            if (t >= points.back().t)  return points.back().freq;
            seekCursor (t, c);
            if (c.t1 <= c.t0) return points[c.cachedIndex].freq;
            if (interp == stepped)
                return points[upic::exactlyEqual (t, c.t1) ? c.cachedIndex : c.cachedIndex - 1].freq;
            double f = (t - c.t0) / (c.t1 - c.t0);
            if (interp == smooth || interp == monotone)
            {
                if (upic::exactlyEqual (t, c.t1)) return points[c.cachedIndex].freq;
                const double blend = f * f * (3.0 - 2.0 * f);
                const double pitch = c.l0 + (c.l1 - c.l0) * blend
                                   + f * (1.0 - f) * ((1.0 - f) * c.tangent0 - f * c.tangent1);
                if (interp == monotone)
                {
                    if (pitch <= std::min (c.l0, c.l1))
                        return std::min (points[c.cachedIndex - 1].freq, points[c.cachedIndex].freq);
                    if (pitch >= std::max (c.l0, c.l1))
                        return std::max (points[c.cachedIndex - 1].freq, points[c.cachedIndex].freq);
                }
                return std::clamp (std::pow (2.0, pitch), kMinFreq, kMaxFreq);
            }
            return std::pow (2.0, c.l0 + (c.l1 - c.l0) * f);
        }
        // 0..1 over arc lifetime
        float lifeAt(double t) const
        {
            double s = startTime(), e = endTime();
            if (e <= s) return 0.0f;
            return (float) std::clamp ((t - s) / (e - s), 0.0, 1.0);
        }
        // per-point pressure intensity curve (linear, 1.0 where no pressure)
        float intensityAt(double t) const
        {
            PitchCursor c;
            return intensityAt (t, c);
        }
        // v1.33.4 (U6-C): the cursor-based intensity - the same segment as
        // the pitch, so it shares the cursor.
        float intensityAt(double t, PitchCursor& c) const
        {
            if (points.empty()) return 1.0f;
            if (t <= points.front().t) return points.front().i;
            if (t >= points.back().t)  return points.back().i;
            seekCursor (t, c);
            if (c.t1 <= c.t0) return c.i1;
            float f = (float) ((t - c.t0) / (c.t1 - c.t0));
            return c.i0 + (c.i1 - c.i0) * f;
        }

    };

    //---------------- the named dynamics (U10) ----------------
    // An UPIC arc carried a label, and the label was picked BEFORE the stroke
    // was drawn: a waveform, an envelope, and an intensity taken from the
    // ppp...fff list rather than read off a continuous dial. Médigue :129 has
    // the 1976 programme asking for "a maximum amplitude chosen from the
    // classical list: ppp to fff", and :134 says the user "has to define its
    // 'label' ... and a maximum intensity from the classical list (ppp, pp, p
    // ... ff, fff)". The clone has always let all three be chosen afterwards;
    // putting the list in the model means the name, the step and the listing
    // (U12) read one table instead of three opinions.
    //
    // The NAMES are the machine's. The NUMBERS below are not, and no source
    // says they were: the machine offered no gauge to read them off. Barrett
    // :349 asks that "the intensity scale on the right of the board should be
    // explicitly calibrated in decibels (dB), since at the moment it is
    // impossible to gauge the intensity in dB of an arc before having drawn
    // it", and McCormack :142 finds the light pen "very difficult to position
    // exactly on the numerical values setting for intensity ... on the scale
    // which is user controlled across the drawing board" - values the operator
    // laid out, not values the machine held. Eight of the corpus's files are
    // image-only scans and five of those are the CIX documents that describe
    // the machine from inside CEMAMu, so this is the absence of a table rather
    // than proof that there was none. Either way the spacing below is this
    // app's own convention, spread evenly over the dial's 1/100th, and the two
    // U10b rows in SelfTestEditingTools.cpp pin it as a choice: an arc stores
    // the float, so editing this table silently re-reads the names on every
    // stroke already drawn as hand-set levels.
    //
    // The list belongs to the model, not to a widget: an arc still stores a
    // float, and choosing a name is a snapping choice.
    namespace dynamics
    {
        // "continuous" - a level that came off the dial, not out of the list.
        constexpr int kContinuous = -1;

        inline int count() { return 8; }

        inline const char* name (int index)
        {
            static const char* const names[8] =
                { "ppp", "pp", "p", "mp", "mf", "f", "ff", "fff" };
            return (index >= 0 && index < 8) ? names[index] : "";
        }

        /** The level a name means in this app, in the same 0..1 units as the
            arc's intensity - this app's convention, not a figure the machine
            carried (see the note above). Evenly spaced over the dial's usable
            range and written to the dial's own 1/100th, so a slider set to a
            name reads back as that name rather than as "continuous". */
        inline double level (int index)
        {
            static const double levels[8] =
                { 0.10, 0.23, 0.36, 0.49, 0.61, 0.74, 0.87, 1.00 };
            if (index < 0) index = 0;
            if (index > 7) index = 7;
            return levels[index];
        }

        /** The name a level is nearest - for reading: it is what a listing
            prints beside a level an arc carries. */
        inline int nearest (double v)
        {
            if (! std::isfinite (v)) return 0;
            int best = 0;
            double bestGap = 1e9;
            for (int i = 0; i < 8; ++i)
            {
                const double gap = std::abs (v - level (i));
                if (gap < bestGap) { bestGap = gap; best = i; }
            }
            return best;
        }

        /** The name a level was taken from, or kContinuous when it is not one
            of the list's own levels. */
        inline int indexOf (double v)
        {
            const int i = nearest (v);
            return std::abs (v - level (i)) <= 1e-6 ? i : kContinuous;
        }

        /** What choosing a name does to a level. */
        inline float snap (float v)
        {
            if (! std::isfinite (v)) return v;
            return (float) level (nearest ((double) v));
        }

        inline const char* nameFor (double v) { return name (nearest (v)); }

        /** A level the way the machine would say it: its name when it is one
            of the list's own, a percentage when it was set by hand. The label
            a stroke is drawn under, the printed listing and the spoken reading
            all use this one rule (U10, U12, U11). */
        inline std::string reading (double v)
        {
            const int i = indexOf (v);
            if (i >= 0) return std::string (name (i));
            return std::to_string ((int) std::lround (std::clamp (v, 0.0, 1.0) * 100.0)) + "%";
        }
    }

    /** U10: the label a stroke is drawn under - the material named in one
        line, the wave, the envelope and the dynamic. A level that is not one
        of the list's own shows as a percentage, which is the difference the
        source draws: the machine's label was a name, not a reading. */
    inline std::string materialLabel (const std::string& wave,
                                      const std::string& env,
                                      double level)
    {
        std::string s = (wave.empty() ? std::string ("-") : wave) + " / "
                      + (env.empty()  ? std::string ("-") : env) + " / "
                      + dynamics::reading (level);
        return s;
    }
}
