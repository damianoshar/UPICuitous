#pragma once

#include "../ExactValue.h"
#include "SelfTestWP7Shared.h"

//==============================================================================
// The WP7 analysis checks (R8.4).
//
// The 441 Hz cycle, the determinism, the RMS/Peak contours and their caps.
//
// The checks are the committed ones; the split only groups them by behaviour.
namespace upic
{
inline void runWP7AnalysisChecks (SelfTest& t)
{
    auto check = [&t] (bool ok, const juce::String& name,
                       const juce::String& detail = {})
    {
        t.check (ok, name, detail);
    };


        //======================================================================
        // 3. The analysis: the 441 Hz cycle (within 1%), determinism, the
        //    RMS/Peak contours and their caps.
        //======================================================================
        {

            constexpr double sr = 44100.0;
            const auto sine = sineBuffer (441.0, 88200, sr);

            const auto a = upic::findBestCycle (sine, sr);
            const auto b = upic::findBestCycle (sine, sr);
            const bool same = a.ok && b.ok
                           && a.startSample == b.startSample
                           && a.lengthSamples == b.lengthSamples
                           && upic::exactlyEqual (a.confidence, b.confidence);
            check (same, "wp7 analysis: the 441 Hz cycle is deterministic");

            check (a.ok && std::abs (a.frequencyHz - 441.0) <= 441.0 * 0.01,
                   "wp7 analysis: the 441 Hz cycle is within 1%",
                   juce::String (a.frequencyHz, 3) + " Hz, length "
                   + juce::String (a.lengthSamples));
            check (a.lengthSamples >= 99 && a.lengthSamples <= 101,
                   "wp7 analysis: the cycle is one period long",
                   juce::String (a.lengthSamples) + " frames");
            check (a.startSample >= 0 && a.startSample + a.lengthSamples <= sine.getNumSamples(),
                   "wp7 analysis: the cycle fits inside the material");

            // A silent lead-in must not hide the loop.
            {
                juce::AudioBuffer<float> lead (1, 88200);
                lead.clear();
                const int leadFrames = 8820;
                for (int i = leadFrames; i < lead.getNumSamples(); ++i)
                    lead.setSample (0, i, 0.7f * (float) std::sin (
                        2.0 * juce::MathConstants<double>::pi * 441.0
                        * (double) (i - leadFrames) / sr));
                const auto c = upic::findBestCycle (lead, sr);
                check (c.ok && std::abs (c.frequencyHz - 441.0) <= 441.0 * 0.01
                       && c.startSample >= leadFrames - 200,
                       "wp7 analysis: a silent lead-in does not hide the cycle",
                       juce::String (c.frequencyHz, 3) + " Hz at "
                       + juce::String (c.startSample));
            }

            // Noise has no cycle.
            {
                juce::AudioBuffer<float> noise (1, 44100);
                juce::Random rng (0x5eed);
                for (int i = 0; i < noise.getNumSamples(); ++i)
                    noise.setSample (0, i, rng.nextFloat() * 2.0f - 1.0f);
                check (! upic::findBestCycle (noise, sr).ok,
                       "wp7 analysis: noise has no cycle");
            }

            // A constant signal has no cycle either (the correlation is
            // undefined, not a perfect match).
            {
                juce::AudioBuffer<float> constant (1, 44100);
                constant.clear();
                for (int i = 0; i < constant.getNumSamples(); ++i)
                    constant.setSample (0, i, 0.5f);
                check (! upic::findBestCycle (constant, sr).ok,
                       "wp7 analysis: a constant signal has no cycle");
            }

            // The zero-crossing alignment keeps the cycle legal.
            {
                const float* data = sine.getReadPointer (0);
                const int aligned = upic::alignCycleToZeroCrossing (
                    data, sine.getNumSamples(), a.startSample, a.lengthSamples);
                check (aligned >= 0 && aligned + a.lengthSamples <= sine.getNumSamples(),
                       "wp7 analysis: the aligned cycle still fits");
            }

            // A decaying tone: the RMS contour decreases monotonically.
            {
                juce::AudioBuffer<float> decay (1, 20000);
                for (int i = 0; i < decay.getNumSamples(); ++i)
                {
                    const float amp = 1.0f - 0.9f * (float) i / (float) decay.getNumSamples();
                    decay.setSample (0, i, amp * (float) std::sin (
                        2.0 * juce::MathConstants<double>::pi * 441.0 * (double) i / sr));
                }
                const auto pts = upic::extractEnvelope (decay, sr,
                                                        upic::EnvelopeMode::RMS, 32);
                bool monotonic = pts.size() == 32;
                if (monotonic)
                    for (size_t i = 1; i < pts.size(); ++i)
                        if (pts[i].y > pts[i - 1].y + 1.0e-4f) { monotonic = false; break; }
                check (monotonic && pts.front().y > pts.back().y,
                       "wp7 analysis: the RMS contour follows a decay",
                       juce::String (pts.empty() ? 0.0f : pts.front().y, 4) + " -> "
                       + juce::String (pts.empty() ? 0.0f : pts.back().y, 4));
                check (! pts.empty() && std::abs (pts.front().x) < 1.0e-6f
                       && std::abs (pts.back().x - 1.0f) < 1.0e-6f,
                       "wp7 analysis: the contour spans the whole material");
            }

            // RMS and Peak differ where the material has a sparse impulse.
            {
                juce::AudioBuffer<float> sparse (1, 20000);
                sparse.clear();
                for (int i = 0; i < 10000; ++i)
                    sparse.setSample (0, i, (i & 1) ? -1.0f : 1.0f);
                sparse.setSample (0, 15000, 1.0f);

                const auto peak = upic::extractEnvelope (sparse, sr,
                                                         upic::EnvelopeMode::Peak, 2);
                const auto rms = upic::extractEnvelope (sparse, sr,
                                                        upic::EnvelopeMode::RMS, 2);
                check (peak.size() == 2 && rms.size() == 2
                       && peak[1].y > 0.99f && rms[1].y < 0.1f,
                       "wp7 analysis: Peak sees a sparse impulse that RMS does not",
                       juce::String (peak.size() > 1 ? peak[1].y : -1.0f, 4) + " / "
                       + juce::String (rms.size() > 1 ? rms[1].y : -1.0f, 4));
            }

            // The contour's caps: 2 points at least, 1000 at most.
            {
                const auto low = upic::extractEnvelope (sine, sr,
                                                        upic::EnvelopeMode::RMS, 1);
                const auto high = upic::extractEnvelope (sine, sr,
                                                         upic::EnvelopeMode::Peak, 5000);
                check (low.size() == 2, "wp7 analysis: a contour has at least two points",
                       juce::String ((int) low.size()));
                check (high.size() == (size_t) upic::limits::kMaxPointsPerEnvelope,
                       "wp7 analysis: a contour is capped at the envelope limit",
                       juce::String ((int) high.size()));
            }

            // The stereo buffer overload cannot cancel antiphase channels:
            // the envelope is the power over both channels.
            {
                juce::AudioBuffer<float> stereo (2, 4410);
                for (int i = 0; i < stereo.getNumSamples(); ++i)
                {
                    const float v = 0.6f * (float) std::sin (
                        2.0 * juce::MathConstants<double>::pi * 441.0 * (double) i / sr);
                    stereo.setSample (0, i, v);
                    stereo.setSample (1, i, -v);
                }
                const auto pts = upic::extractEnvelope (stereo, sr,
                                                        upic::EnvelopeMode::RMS, 8);
                bool any = false;
                for (const auto& p : pts) any = any || p.y > 0.5f;
                check (pts.size() == 8 && any,
                       "wp7 analysis: an antiphase stereo contour is not cancelled");
            }
        }
}
}
