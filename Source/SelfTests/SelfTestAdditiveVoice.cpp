#include <JuceHeader.h>
#include "SelfTest.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include "../AdditiveVoice.h"

//==============================================================================
// U9: the additive voice - a bank of partials that rides the arc's own frequency.
//
// The host could already sum partials into a waveform, but only as a bake:
// WaveformShapes.h turns a list of amplitudes into one stored cycle, so the
// spectrum is fixed at the moment the wave is made and a glissando drags that
// fixed spectrum underneath the pitch. The live form is what the machine had as
// its second kind of oscillator, and this suite is its contract before the
// engine is asked to use it:
//
// - the ceiling: Pape's figure of sixty-four oscillators to a page, applied to a
//   single bank, with the citation kept apart from Xenakis's sixty-four stored
//   waveforms so one cannot be mistaken for the other;
// - the door: every partial comes from untrusted input, so count, ratio,
//   amplitude and start phase are clamped rather than obeyed;
// - the tracking: the partial's frequency is the arc's frequency times its
//   ratio, which is the whole difference from a wavetable;
// - the level: a wide bank sums to more than full scale, so normalisation is the
//   rule and turning it off is allowed to overload, on purpose;
// - the reuse: a slot taken from the engine's pool starts at the new bank's own
//   start phases, because the alternative is an arc inheriting a timbre.

namespace
{
    // The voice takes its cycle from the caller, the same way the phase modulation
    // voice does. A sine standing in for a wave table proves the two routes agree
    // when the table is a sine, which is what makes the shared state safe for the
    // live path and the offline path alike.
    struct SineCycle
    {
        float valueAt (float phase01) const
        {
            return std::sin (6.283185307179586f * phase01);
        }
    };

    constexpr double kTwoPi = 6.283185307179586476925286766559;
    constexpr double kRate = 44100.0;
}

void upic::runAdditiveVoiceChecks (upic::SelfTest& t)
{
    auto check = [&t] (bool ok, const juce::String& name, const juce::String& detail = {})
    {
        t.check (ok, name, detail);
    };

    using namespace upic::additive;
    const SineCycle cycle;
    const SineCycle* useCycle = &cycle;
    const SineCycle* noCycle = nullptr;

    // --- the ceiling ------------------------------------------------------
    check (kMaxPartials == 64,
           "U9 a bank holds Pape's sixty-four partials",
           juce::String (kMaxPartials) + " partials");

    {
        std::vector<Partial> wild (70, Partial { 1000.0, 9.0, 2.75 });
        const VoiceSettings s = voiceSettings (wild.data(), 70);
        check (s.count == kMaxPartials,
               "U9 a bank wider than the ceiling is cut to it",
               juce::String (s.count) + " partials kept of 70 offered");
        check (s.partials[0].ratio == kRatioMax,
               "U9 an impossible ratio is clamped to the top of the bank's range",
               juce::String (s.partials[0].ratio));
        check (s.partials[0].amplitude == kAmplitudeMax,
               "U9 an impossible amplitude is clamped to unity",
               juce::String (s.partials[0].amplitude));
        check (s.partials[0].startPhase >= 0.0 && s.partials[0].startPhase < 1.0,
               "U9 a start phase outside a turn comes back inside it",
               juce::String (s.partials[0].startPhase));
    }

    {
        const VoiceSettings none = voiceSettings (nullptr, 0);
        const VoiceSettings negative = voiceSettings (nullptr, -5);
        check (none.count == 0 && negative.count == 0,
               "U9 an empty or negative bank is silent, not broken",
               juce::String (none.count) + " and " + juce::String (negative.count));
    }

    // --- the tracking: this is the difference from a baked wave -----------
    {
        Partial fundamental { 1.0, 1.0, 0.0 };
        const VoiceSettings single = voiceSettings (&fundamental, 1, true);
        VoiceState state;
        state.reset (single);
        double worst = 0.0;
        for (int i = 0; i < 512; ++i)
        {
            // The voice sounds at the phase it holds and advances afterwards, the
            // way PhaseModulation.h's chain does, so sample i is the i-th step.
            const double expected = std::sin (kTwoPi * 440.0 * i / kRate);
            const float got = state.nextSample (single, 440.0, 1.0 / kRate, noCycle);
            worst = std::max (worst, std::abs ((double) got - expected));
        }
        check (worst < 2e-4,
               "U9 a one-partial bank at ratio one is the arc's own sine",
               juce::String (worst) + " worst error over 512 samples");

        VoiceState plain, shaped;
        plain.reset (single);
        shaped.reset (single);
        double agreeWorst = 0.0;
        for (int i = 0; i < 256; ++i)
        {
            const float a = plain.nextSample (single, 440.0, 1.0 / kRate, noCycle);
            const float b = shaped.nextSample (single, 440.0, 1.0 / kRate, useCycle);
            agreeWorst = std::max (agreeWorst, (double) std::abs (a - b));
        }
        check (agreeWorst < 2e-4,
               "U9 the cycle route and the sine route agree when the cycle is a sine",
               juce::String (agreeWorst) + " worst difference");
    }

    {
        Partial third { 3.0, 1.0, 0.0 };
        const VoiceSettings qs = voiceSettings (&third, 1, true);
        VoiceState low, high;
        low.reset (qs);
        high.reset (qs);
        for (int i = 0; i < 100; ++i)
        {
            low.nextSample (qs, 220.0, 1.0 / kRate, noCycle);
            high.nextSample (qs, 440.0, 1.0 / kRate, noCycle);
        }
        // Both climbed from the same start, so the second's phase is twice the
        // first's modulo a turn. Comparing the raw climb avoids the wrap.
        const double climbLow = 100.0 * kTwoPi * (220.0 * 3.0) / kRate;
        const double climbHigh = 100.0 * kTwoPi * (440.0 * 3.0) / kRate;
        const double wrappedLow = low.phase[0];
        const double wrappedHigh = high.phase[0];
        const double atLow = std::fmod (climbLow, kTwoPi);
        const double atHigh = std::fmod (climbHigh, kTwoPi);
        check (std::abs (wrappedLow - atLow) < 1e-6 && std::abs (wrappedHigh - atHigh) < 1e-6,
               "U9 a partial rides the arc's frequency, so twice the arc is twice the climb",
               juce::String (wrappedLow) + " at 220, " + juce::String (wrappedHigh)
                   + " at 440, against " + juce::String (atLow) + " and " + juce::String (atHigh));
    }

    // --- the level --------------------------------------------------------
    {
        std::vector<Partial> loud (64, Partial { 1.0, 1.0, 0.0 });
        VoiceState normalised, raw;
        const VoiceSettings on = voiceSettings (loud.data(), 64, true);
        const VoiceSettings off = voiceSettings (loud.data(), 64, false);
        normalised.reset (on);
        raw.reset (off);
        float peakOn = 0.0f, peakOff = 0.0f;
        for (int i = 0; i < 4096; ++i)
        {
            peakOn = std::max (peakOn, std::abs (normalised.nextSample (on, 200.0,
                                                                        1.0 / kRate, noCycle)));
            peakOff = std::max (peakOff, std::abs (raw.nextSample (off, 200.0,
                                                                   1.0 / kRate, noCycle)));
        }
        check (peakOn <= 1.0f,
               "U9 sixty-four unit partials stay inside full scale",
               juce::String (peakOn) + " peak");
        check (peakOff > 1.0f,
               "U9 the same bank with normalisation off is allowed to overload",
               juce::String (peakOff) + " peak");
    }

    // --- the named banks --------------------------------------------------
    {
        bool faithful = true;
        juce::String detail;
        for (const Preset& p : presets())
        {
            const VoiceSettings s = voiceSettings (p);
            const double firstRatio = p.ratioBase;
            const double secondRatio = p.oddOnly ? p.ratioBase * 3.0 : p.ratioBase * 2.0;
            if (s.count != p.count || std::abs (s.partials[0].ratio - firstRatio) > 1e-9
                || (p.count > 1 && std::abs (s.partials[1].ratio - secondRatio) > 1e-9))
            {
                faithful = false;
                detail = juce::String (p.name) + ": " + juce::String (s.count)
                    + " partials at " + juce::String (s.partials[0].ratio) + "/"
                    + juce::String (s.partials[1].ratio);
                break;
            }
        }
        check (faithful, "U9 every named bank writes its own count, base and spacing", detail);
        check (! presets().empty() && presets().back().count == kMaxPartials,
               "U9 the widest named bank is the whole ceiling",
               juce::String (presets().back().count) + " partials");
    }

    // --- the reuse of a pooled slot ---------------------------------------
    {
        const VoiceSettings wide = harmonicBank (8, 0.5);
        Partial z { 1.0, 1.0, 0.0 };
        const VoiceSettings narrow = voiceSettings (&z, 1, true);
        VoiceState slot;
        slot.reset (wide);
        for (int i = 0; i < 64; ++i)
            slot.nextSample (wide, 300.0, 1.0 / kRate, noCycle);
        slot.reset (narrow);
        bool cleared = slot.phase[0] == 0.0;
        for (int k = 1; k < kMaxPartials; ++k)
            cleared = cleared && slot.phase[k] == 0.0;
        check (cleared, "U9 a slot taken again starts at the new bank, not the old arc",
               cleared ? juce::String ("all 64 phases reset") : juce::String ("a phase survived"));

        // The start phase is the first thing heard, not the first advance. It is
        // written in turns, so an eighth of a turn is the sine at 45 degrees - a
        // value a radians/turns mix-up cannot produce by accident (a quarter turn
        // would have been the peak, which a wrap can also land on).
        Partial eighthTurn { 1.0, 1.0, 0.125 };
        const VoiceSettings shifted = voiceSettings (&eighthTurn, 1, true);
        VoiceState fresh;
        fresh.reset (shifted);
        const float first = fresh.nextSample (shifted, 0.0, 1.0 / kRate, noCycle);
        check (std::abs (first - 0.70710678f) < 1e-4f,
               "U9 a fresh bank sounds at its own start phase",
               juce::String (first));
    }
}
