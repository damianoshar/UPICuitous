#pragma once

//==============================================================================
// D4: the symmetry and harmonic brush.
//
// The drawing tools share one commit path (ScoreEditor::commitCurve). After a
// stroke, line, polyline or shape has been quantised, this header derives the
// copies that symmetry and the harmonic brush add to the same gesture:
//
//   - a time mirror about a vertical axis:  t' = 2 * axisT - t
//   - a pitch mirror about a horizontal axis: log2 (f') = 2 * axisLog2 - log2 (f)
//   - harmonic interval copies: f' = f * 2^(semitones / 12)
//
// The time is clamped to the page, the frequency to the model's allowed
// range, and each copy's points are sorted and de-duplicated the way the
// commit path does. The header is free of JUCE: the formulas, the copy order
// and the interval list are checkable without a window.
//
// Settings are view preferences (session state), never part of the piece.
// The axis fields are fractions: `axisTime` runs 0..1 across the page's
// duration and `axisPitch` runs 0..1 across the page's log2 ambitus. When
// `customAxis` is off the axes sit at the centre of each (0.5 and 0.5).
//==============================================================================

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "Arc.h"
#include "UpicConstants.h"

namespace upic
{
    namespace symmetry
    {
        enum class Mode : int
        {
            Off = 0,
            TimeMirror,
            PitchMirror,
            Both,
            count
        };

        inline const char* modeName (Mode m) noexcept
        {
            switch (m)
            {
                case Mode::Off:         return "Off";
                case Mode::TimeMirror:  return "Mirror in time";
                case Mode::PitchMirror: return "Mirror in pitch";
                case Mode::Both:        return "Both";
                case Mode::count:
                default:                return "Off";
            }
        }

        inline bool hasTimeMirror (Mode m) noexcept
        {
            return m == Mode::TimeMirror || m == Mode::Both;
        }

        inline bool hasPitchMirror (Mode m) noexcept
        {
            return m == Mode::PitchMirror || m == Mode::Both;
        }

        /** The symmetry and harmonic brush options. Session state, never the
            piece. */
        struct SymmetrySettings
        {
            Mode mode = Mode::Off;
            bool customAxis = false;
            double axisTime = 0.5;       // 0..1 across the page's duration
            double axisPitch = 0.5;      // 0..1 across the page's log2 ambitus
            std::vector<int> intervals;  // harmonic semitone offsets, e.g. { 12, 7 }
        };

        inline bool isActive (const SymmetrySettings& s) noexcept
        {
            return s.mode != Mode::Off || ! s.intervals.empty();
        }

        inline bool hasHarmonics (const SymmetrySettings& s) noexcept
        {
            return ! s.intervals.empty();
        }

        /** The interval list the brush actually uses: zero and duplicates are
            dropped, the order is kept, each offset is clamped to +-120
            semitones and the list is capped at 16 entries. */
        inline std::vector<int> normaliseIntervals (const std::vector<int>& in)
        {
            std::vector<int> out;
            for (int v : in)
            {
                const int s = std::clamp (v, -120, 120);
                if (s == 0) continue;
                if (std::find (out.begin(), out.end(), s) != out.end()) continue;
                if (out.size() >= 16) break;
                out.push_back (s);
            }
            return out;
        }

        /** The interval list as "12, 7, -5". */
        inline std::string intervalText (const std::vector<int>& intervals)
        {
            std::string out;
            for (size_t i = 0; i < intervals.size(); ++i)
            {
                if (i > 0) out += ", ";
                out += std::to_string (intervals[i]);
            }
            return out;
        }

        /** The interval list from text: every signed integer found is an
            offset ("12, 7, -5" or a preset caption like "Octave (+12)"). */
        inline std::vector<int> parseIntervals (const std::string& text)
        {
            std::vector<int> out;
            size_t i = 0;
            while (i < text.size())
            {
                const bool digit = text[i] >= '0' && text[i] <= '9';
                const bool sign = (text[i] == '-' || text[i] == '+')
                                  && i + 1 < text.size()
                                  && text[i + 1] >= '0' && text[i + 1] <= '9';
                if (sign || digit)
                {
                    bool negative = false;
                    if (sign)
                    {
                        negative = text[i] == '-';
                        ++i;
                    }
                    int value = 0;
                    while (i < text.size() && text[i] >= '0' && text[i] <= '9')
                    {
                        if (value < 100000) value = value * 10 + (text[i] - '0');
                        ++i;
                    }
                    out.push_back (negative ? -value : value);
                }
                else
                {
                    ++i;
                }
            }
            return normaliseIntervals (out);
        }

        /** The resolved mirror axes in the page's own units. */
        struct Axis
        {
            double timeSec = 0.0;
            double log2Freq = 0.0;
        };

        /** Resolve the axes: the page's centres when `customAxis` is off, or
            the stored fractions when it is on. */
        inline Axis resolveAxis (const SymmetrySettings& s, double durationSec,
                                 double pitchLo, double pitchHi)
        {
            const double dur = std::max (0.0, durationSec);
            const double lo = std::log2 (std::max (1.0e-6, pitchLo));
            const double hi = std::log2 (std::max (1.0e-6, pitchHi));
            const double t = s.customAxis ? std::clamp (s.axisTime, 0.0, 1.0) : 0.5;
            const double p = s.customAxis ? std::clamp (s.axisPitch, 0.0, 1.0) : 0.5;
            return { t * dur, lo + p * (hi - lo) };
        }

        inline double clampFreq (double f) noexcept
        {
            return std::clamp (f, kMinFreq, kMaxFreq);
        }

        /** The time mirror of one point, clamped to the page. */
        inline double mirrorTime (double t, double axisTimeSec, double durationSec) noexcept
        {
            return std::clamp (2.0 * axisTimeSec - t, 0.0, std::max (0.0, durationSec));
        }

        /** The pitch mirror of one frequency in log2 space, clamped to the
            allowed range. */
        inline double mirrorFreq (double f, double axisLog2) noexcept
        {
            const double lf = 2.0 * axisLog2 - std::log2 (std::max (f, kMinFreq));
            return clampFreq (std::pow (2.0, lf));
        }

        /** An interval copy of one frequency, clamped to the allowed range. */
        inline double transposeFreq (double f, int semitones) noexcept
        {
            return clampFreq (f * std::pow (2.0, (double) semitones / 12.0));
        }

        /** One copy of the drawn curve: optional mirrors and optional
            harmonic transposition. */
        struct CopySpec
        {
            bool mirrorInTime = false;
            bool mirrorInPitch = false;
            int semitones = 0;
        };

        /** The copies a stroke makes, in deterministic order.
            - With a mirror mode on, the drawn stroke's mirrors come first:
              TimeMirror -> { time }, PitchMirror -> { pitch },
              Both -> { time, pitch, time + pitch }.
            - Then each harmonic interval (in the settings' order): the
              transposed copy, followed by its mirrors.
            - With symmetry off, only the harmonic copies are made. */
        inline std::vector<CopySpec> copySpecs (const SymmetrySettings& s)
        {
            std::vector<CopySpec> out;
            auto addMirrors = [&out, &s] (int semitones)
            {
                if (s.mode == Mode::TimeMirror)
                    out.push_back ({ true, false, semitones });
                else if (s.mode == Mode::PitchMirror)
                    out.push_back ({ false, true, semitones });
                else if (s.mode == Mode::Both)
                {
                    out.push_back ({ true, false, semitones });
                    out.push_back ({ false, true, semitones });
                    out.push_back ({ true, true, semitones });
                }
            };

            addMirrors (0);
            for (int semitones : normaliseIntervals (s.intervals))
            {
                out.push_back ({ false, false, semitones });
                addMirrors (semitones);
            }
            return out;
        }

        /** Derive one copy from the quantised points. The transposition is
            applied first (as the exact ratio f * 2^(semitones/12)) and the
            mirrors after it; time is clamped to the page, frequency to the
            allowed range, then the points are sorted stably by time and
            de-duplicated with the commit path's minimum spacing. The result
            may hold fewer than two points (the caller drops such a copy). */
        inline std::vector<ArcPoint> transformPoints (const std::vector<ArcPoint>& pts,
                                                      const CopySpec& spec,
                                                      const Axis& axis,
                                                      double durationSec,
                                                      double minSpacingSec)
        {
            const double dur = std::max (0.0, durationSec);
            const double spacing = std::max (0.0, minSpacingSec);
            const double ratio = spec.semitones != 0
                                     ? std::pow (2.0, (double) spec.semitones / 12.0)
                                     : 1.0;
            std::vector<ArcPoint> out;
            out.reserve (pts.size());
            for (const auto& p : pts)
            {
                double t = p.t;
                double f = p.freq;
                t = std::clamp (t, 0.0, dur);
                f = clampFreq (f);
                if (spec.semitones != 0)
                    f = clampFreq (f * ratio);
                if (spec.mirrorInPitch)
                    f = mirrorFreq (f, axis.log2Freq);
                if (spec.mirrorInTime)
                    t = mirrorTime (t, axis.timeSec, dur);
                t = std::clamp (t, 0.0, dur);
                out.push_back ({ t, f, p.i });
            }
            std::stable_sort (out.begin(), out.end(),
                              [] (const ArcPoint& a, const ArcPoint& b) { return a.t < b.t; });
            std::vector<ArcPoint> kept;
            kept.reserve (out.size());
            double lastT = -1.0;
            for (const auto& q : out)
            {
                if (q.t <= lastT + spacing) continue;
                kept.push_back (q);
                lastT = q.t;
            }
            return kept;
        }
    }
}
