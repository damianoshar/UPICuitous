#include "HostTestAccess.h"
#include "../ExactValue.h"
#include <JuceHeader.h>
#include "SelfTest.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include "../AdditiveVoice.h"
#include "../MainComponent.h"
#include "../MaterialInspector.h"
#include "SelfTestAccess.h"

//==============================================================================
// U9: the additive voice - a bank of partials that rides the arc's own frequency.
//
// The host could already sum partials into a waveform, but only as a bake:
// WaveformShapes.h turns a list of amplitudes into one stored cycle, so the
// spectrum is fixed at the moment the wave is made and a glissando drags that
// fixed spectrum underneath the pitch. The live form is what the machine had as
// its second kind of oscillator, and this suite is its contract:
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
//   start phases, because the alternative is an arc inheriting a timbre;
// - the wiring: a mode-5 arc is routed to the voice, carries its own bank fields
//   to it, and gives the slot back when the engine stops;
// - the panel: the Bank card's dials and switches write the selected bank arc and
//   read it back, one drag being one undo step (U9g);
// - the birth: a stroke drawn on the bank layer and a copy pasted onto it take the
//   bank the card shows, because an empty bank is silent (U9g).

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
        check (upic::exactlyEqual (s.partials[0].ratio, kRatioMax),
               "U9 an impossible ratio is clamped to the top of the bank's range",
               juce::String (s.partials[0].ratio));
        check (upic::exactlyEqual (s.partials[0].amplitude, kAmplitudeMax),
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
        bool cleared = upic::exactlyEqual (slot.phase[0], 0.0);
        for (int k = 1; k < kMaxPartials; ++k)
            cleared = cleared && upic::exactlyEqual (slot.phase[(size_t) k], 0.0);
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

    // --- the engine plays it (U9e) ----------------------------------------
    //
    // Everything above is the model's own contract. These rows are the wiring's:
    // that a mode-5 arc is handed to the additive voice instead of falling through
    // to the wavetable renderer, that the arc's five bank fields reach the voice
    // rather than being dropped on the way, and that the pool the voices live in is
    // emptied when the engine stops. They are written as comparisons rather than as
    // expected samples on purpose - what one second of a sum of partials looks like
    // belongs to the section above, and a row that re-derives it here would only
    // duplicate a failure.
    {
        auto bankArc = [] (int id, int count, double base, double rolloff,
                           bool oddOnly, bool normalise) {
            upic::Arc a;
            a.id = id; a.mode = 5; a.intensity = 1.0f;
            a.addCount = count; a.addRatioBase = base; a.addRolloff = rolloff;
            a.addOddOnly = oddOnly; a.addNormalise = normalise;
            return a;
        };

        juce::AudioBuffer<float> eight, wide, odd, norm32, raw32, empty;

        const float seconds = 1.0f;

        struct Measured
        {
            float peak = 0.0f;
            bool finite = true;
        };

        auto measure = [] (const juce::AudioBuffer<float>& buf) {
            Measured m;
            for (int ch = 0; ch < buf.getNumChannels(); ++ch)
                for (int i = 0; i < buf.getNumSamples(); ++i)
                {
                    const float v = buf.getSample (ch, i);
                    if (! std::isfinite (v)) { m.finite = false; continue; }
                    m.peak = std::max (m.peak, std::abs (v));
                }
            return m;
        };

        auto renderOne = [seconds] (const upic::Arc& a, juce::AudioBuffer<float>& buf) {
            upic::Page pg; pg.durationSec = seconds;
            upic::Arc drawn = a;
            drawn.points = { { 0.0, 220.0 }, { (double) seconds, 220.0 } };
            pg.arcs.push_back (drawn);
            buf.setSize (2, (int) (kRate * seconds));
            buf.clear();
            std::vector<upic::Envelope> envs;
            upic::Envelope flat; flat.presetFlat(); envs.push_back (flat);
            std::vector<upic::SampleSlot> noSlots;
            UpicEngine e; e.prepare (kRate, 8192);
            e.renderPageOffline (pg, upic::defaultWaveforms(), envs, noSlots, buf, kRate, 1.0f);
        };

        renderOne (bankArc (1, 8, 1.0, 0.5, false, true), eight);
        const Measured m8 = measure (eight);
        check (m8.peak > 0.02f && m8.finite,
               "U9e a mode-5 arc sounds through the engine",
               juce::String (m8.peak, 4) + (m8.finite ? " finite" : " not finite"));

        // A bank with no partials is the machine's rest written as a voice: the
        // arc still exists, the arc still holds a place in the pool, and nothing
        // comes out. Silence here is a property of the wiring, not of an empty
        // buffer, which is why the row reads the peak and not the file size.
        renderOne (bankArc (2, 0, 1.0, 0.5, false, true), empty);
        const Measured m0 = measure (empty);
        check (upic::exactlyEqual (m0.peak, 0.0f), "U9e a bank with no partials is silent",
               juce::String (m0.peak, 6));

        renderOne (bankArc (3, 16, 1.0, 0.5, false, true), wide);
        auto differing = [] (const juce::AudioBuffer<float>& a,
                             const juce::AudioBuffer<float>& b) {
            int n = 0;
            const int count = std::min (a.getNumSamples(), b.getNumSamples());
            for (int i = 0; i < count; ++i)
                if (std::abs (a.getSample (0, i) - b.getSample (0, i)) > 1e-3f) ++n;
            return n;
        };
        const int widthDiffs = differing (wide, eight);
        check (widthDiffs > (int) (kRate * 0.1),
               "U9e a wider bank changes the sound at the same pitch",
               juce::String (widthDiffs) + " samples differ (expect over "
               + juce::String ((int) (kRate * 0.1)) + ")");

        renderOne (bankArc (4, 8, 1.0, 0.5, true, true), odd);
        const int oddDiffs = differing (odd, eight);
        check (oddDiffs > (int) (kRate * 0.1),
               "U9e the arc's odd-only flag reaches the bank it sounds",
               juce::String (oddDiffs) + " samples differ");

        // The level row compares the two renderings of one bank rather than naming
        // a peak, because the page's own gain, the master fader and the edge fades
        // all stand between the voice and the buffer, and a threshold would be a
        // test of them. Dividing by the bank's weight has to show up as a lower
        // peak whatever else is applied to both.
        renderOne (bankArc (5, 32, 1.0, 0.05, false, true), norm32);
        renderOne (bankArc (6, 32, 1.0, 0.05, false, false), raw32);
        const Measured nrm = measure (norm32), unr = measure (raw32);
        check (unr.peak > nrm.peak * 2.0f && unr.finite,
               "U9e the arc's normalise flag decides the bank's level",
               juce::String (nrm.peak, 3) + " against " + juce::String (unr.peak, 3));

        // A drawn slope has to move the partials with it. The row reads the pitch
        // back out of the buffer as period counts, because that is the one thing a
        // fixed spectrum dragged under a glissando cannot do: it would report the
        // same count in both halves of a page that climbs fivefold.
        {
            upic::Arc sweep = bankArc (7, 8, 1.0, 0.5, false, true);
            upic::Page pg; pg.durationSec = 4.0;
            sweep.points = { { 0.0, 150.0 }, { 4.0, 1200.0 } };
            pg.arcs.push_back (sweep);
            juce::AudioBuffer<float> buf;
            buf.setSize (2, (int) (kRate * 4));
            buf.clear();
            std::vector<upic::Envelope> envs;
            upic::Envelope flat; flat.presetFlat(); envs.push_back (flat);
            std::vector<upic::SampleSlot> noSlots;
            UpicEngine e; e.prepare (kRate, 8192);
            e.renderPageOffline (pg, upic::defaultWaveforms(), envs, noSlots, buf, kRate, 1.0f);
            auto crossings = [&buf] (int from, int to) {
                int n = 0; bool high = false;
                for (int i = from; i < to; ++i)
                {
                    const float v = buf.getSample (0, i);
                    if (! std::isfinite (v)) continue;
                    if (! high && v > 0.0f) { high = true; ++n; }
                    else if (high && v < 0.0f) high = false;
                }
                return n;
            };
            const int low = crossings (0, (int) (kRate * 0.5));
            const int high = crossings ((int) (kRate * 3.5), (int) (kRate * 4.0));
            check (low > 0 && high > low * 3,
                   "U9e a mode-5 glissando moves the bank with the arc",
                   juce::String (low) + " crossings per half second against "
                   + juce::String (high));
        }

        // Two arcs, two voices, and a stop that empties the pool. The second half is
        // the reason this row is here rather than in the model section: the additive
        // pool is new state on an engine that is prepared and reset again between an
        // edit, an export and a take, and a slot that survives a reset is a voice
        // that keeps sounding a bank nobody asked for.
        {
            upic::Page pg; pg.durationSec = 1.0;
            upic::Arc a1 = bankArc (11, 4, 1.0, 0.5, false, true);
            a1.points = { { 0.0, 300.0 }, { 1.0, 300.0 } };
            upic::Arc a2 = bankArc (12, 8, 2.0, 0.5, false, true);
            a2.points = { { 0.0, 300.0 }, { 1.0, 300.0 } };
            pg.arcs.push_back (a1); pg.arcs.push_back (a2);
            juce::AudioBuffer<float> buf;
            buf.setSize (2, (int) kRate);
            buf.clear();
            std::vector<upic::Envelope> envs;
            upic::Envelope flat; flat.presetFlat(); envs.push_back (flat);
            std::vector<upic::SampleSlot> noSlots;
            UpicEngine e; e.prepare (kRate, 8192);
            e.renderPageOffline (pg, upic::defaultWaveforms(), envs, noSlots, buf, kRate, 1.0f);
            check (SelfTestAccess::activeVoiceCount (e) == 0 && buf.getMagnitude (0, buf.getNumSamples()) > 0.0f,
                   "M85 offline additive voices produce audio without occupying live slots");
            buf.clear();
            e.render (pg, 0.0, upic::defaultWaveforms(), envs, noSlots,
                      buf.getWritePointer (0), buf.getWritePointer (1), 512, 1.0f);
            const int held = SelfTestAccess::activeVoiceCount (e);
            e.reset();
            const int after = SelfTestAccess::activeVoiceCount (e);
            check (held == 2 && after == 0,
                   "U9e two banks hold two voices and a stop empties the pool",
                   juce::String (held) + " held, " + juce::String (after) + " after reset");
        }
    }

    // --- the panel writes it (U9g) ----------------------------------------
    //
    // The Bank card is the bank's only way in. Turning a dial has to land on the
    // selected arc's own bank, on bank arcs only, and as one undo step - the
    // alternative is a piece that looks edited and sounds untouched, or an undo
    // history with one entry per pixel. The rows drive the real handlers, the same
    // notification a drag sends, and read the arc back out of the model.
    {
        namespace mi = upic::material_inspector;

        auto mcHolder = std::make_unique<MainComponent>();
        auto& mc = *mcHolder;
        mc.setSize (1280, 800);

        // The anchor: the arcs are really on the page and the card is really bound.
        // Every row below reads through these, so a row cannot pass on an absence.
        check (mc.loadFromVar (juce::JSON::parse (
                   "{\"pages\":[{\"duration\":4,\"nextArcId\":4,\"arcs\":["
                   "{\"id\":1,\"mode\":5,\"addCount\":4,\"addRatioBase\":1.0,\"addRolloff\":0.5,"
                   "\"points\":[{\"t\":0,\"f\":220},{\"t\":2,\"f\":440}]},"
                   "{\"id\":2,\"mode\":0,"
                   "\"points\":[{\"t\":0,\"f\":330},{\"t\":2,\"f\":330}]},"
                   "{\"id\":3,\"mode\":5,\"addCount\":9,\"addRatioBase\":2.0,\"addRolloff\":1.5,"
                   "\"addOddOnly\":true,\"addNormalise\":false,"
                   "\"points\":[{\"t\":0,\"f\":200},{\"t\":2,\"f\":200}]}]}]}")),
               "U9g a piece with two bank arcs and an oscillator arc loads");

        auto arc = [&mc] (int id) { return SelfTestAccess::arcOnPage (mc, id); };
        auto dial = [&mc] (mi::Control role) -> double
        {
            auto* s = dynamic_cast<juce::Slider*> (
                          SelfTestAccess::materialControl (mc, (int) role));
            return s != nullptr ? s->getValue() : -1.0;
        };
        auto switchOn = [&mc] (mi::Control role)
        {
            auto* b = dynamic_cast<juce::Button*> (
                          SelfTestAccess::materialControl (mc, (int) role));
            return b != nullptr && b->getToggleState();
        };

        check (arc (1).addCount == 4 && arc (2).id == 2 && arc (3).addCount == 9
               && dial (mi::Control::BankCount) >= 0.0
               && dial (mi::Control::BankBase) >= 0.0
               && dial (mi::Control::BankRolloff) >= 0.0,
               "U9g the bank arcs are on the page and the card is bound");

        // The Bank material has no tab to click yet (U9h), so the rows stand on the
        // material through the door the tabs use - which is also the canvas's layer,
        // and the score filters its selection by layer.
        SelfTestAccess::setMaterialMode (mc, 5);

        SelfTestAccess::selectArcsAndSync (mc, { 1 });
        check (SelfTestAccess::selectedArcCount (mc) == 1
               && std::abs (dial (mi::Control::BankCount) - 4.0) < 1e-9
               && std::abs (dial (mi::Control::BankBase) - 1.0) < 1e-9
               && std::abs (dial (mi::Control::BankRolloff) - 0.5) < 1e-9
               && ! switchOn (mi::Control::BankOdd)
               && switchOn (mi::Control::BankNormalise),
               "U9g selecting a bank arc puts its bank on the dials",
               juce::String (dial (mi::Control::BankCount)) + "/"
                 + juce::String (dial (mi::Control::BankBase)) + "/"
                 + juce::String (dial (mi::Control::BankRolloff)));

        SelfTestAccess::selectArcsAndSync (mc, { 3 });
        check (std::abs (dial (mi::Control::BankCount) - 9.0) < 1e-9
               && std::abs (dial (mi::Control::BankBase) - 2.0) < 1e-9
               && std::abs (dial (mi::Control::BankRolloff) - 1.5) < 1e-9
               && switchOn (mi::Control::BankOdd)
               && ! switchOn (mi::Control::BankNormalise),
               "U9g a bank arc with its switches off reads back off",
               juce::String (switchOn (mi::Control::BankOdd) ? 1 : 0) + "/"
                 + juce::String (switchOn (mi::Control::BankNormalise) ? 1 : 0));

        // --- the dials write the selection, and only the selection -----------
        SelfTestAccess::selectArcsAndSync (mc, { 1 });
        SelfTestAccess::bankCount (mc, 20.0);
        check (arc (1).addCount == 20,
               "U9g the partials dial writes the selected bank arc",
               juce::String (arc (1).addCount));

        SelfTestAccess::bankBase (mc, 2.5);
        SelfTestAccess::bankRolloff (mc, 3.0);
        const auto written = arc (1);
        check (std::abs (written.addRatioBase - 2.5) < 1e-9
               && std::abs (written.addRolloff - 3.0) < 1e-9
               && written.addCount == 20,
               "U9g the base and the rolloff dials write the same arc",
               juce::String (written.addRatioBase) + "/"
                 + juce::String (written.addRolloff));

        // Arc 2 is another material and arc 3 is this material unselected: a write
        // that swept the page would move both, and a sweep of every mode-5 arc would
        // move the second one alone.
        check (arc (2).addCount == 0 && arc (3).addCount == 9,
               "U9g a bank dial writes the selection and not the page",
               juce::String (arc (2).addCount) + " / " + juce::String (arc (3).addCount));

        SelfTestAccess::bankOdd (mc, true);
        SelfTestAccess::bankNormalise (mc, false);
        const auto switched = arc (1);
        check (switched.addOddOnly && ! switched.addNormalise,
               "U9g the two switches write the selected bank arc",
               juce::String (switched.addOddOnly ? "odd" : "all") + ", "
                 + juce::String (switched.addNormalise ? "normalised" : "raw"));

        // The 20 the dial above left, kept where both later blocks can read it.
        const int before = arc (1).addCount;

        // --- a drag is one step ---------------------------------------------
        {
            SelfTestAccess::bankDragBegin (mc);
            SelfTestAccess::bankCount (mc, 32.0);
            SelfTestAccess::bankCount (mc, 48.0);
            SelfTestAccess::bankCount (mc, 64.0);
            SelfTestAccess::bankDragEnd (mc);
            check (arc (1).addCount == 64,
                   "U9g a drag of the partials dial reaches the arc it started on",
                   juce::String (arc (1).addCount));

            SelfTestAccess::undoPiece (mc);
            check (arc (1).addCount == before,
                   "U9g one undo takes back the whole dial drag",
                   juce::String (arc (1).addCount) + " after one undo, "
                     + juce::String (before) + " before the drag");
        }

        // --- with nothing selected the dial does nothing ---------------------
        SelfTestAccess::selectArcsAndSync (mc, {});
        SelfTestAccess::bankCount (mc, 12.0);
        check (SelfTestAccess::selectedArcCount (mc) == 0
               && arc (1).addCount == before && arc (3).addCount == 9,
               "U9g a dial with nothing selected writes no arc",
               juce::String (SelfTestAccess::selectedArcCount (mc)) + " selected, "
                 + juce::String (arc (1).addCount) + " / " + juce::String (arc (3).addCount));

        // --- the panel's bank is the file's bank ----------------------------
        //
        // The codec's own rows are U9f's; this one is about the panel: the values
        // the dials wrote are the values that come back, so the card and the piece
        // cannot drift apart.
        {
            const auto piece = mc.pieceToVar();
            check (mc.loadFromVar (piece), "U9g the piece the dials wrote loads back");
            const auto kept = arc (1);
            check (kept.addCount == before
                   && std::abs (kept.addRatioBase - 2.5) < 1e-9
                   && std::abs (kept.addRolloff - 3.0) < 1e-9
                   && kept.addOddOnly && ! kept.addNormalise,
                   "U9g the reloaded arc keeps the bank the dials set",
                   juce::String (kept.addCount) + "/" + juce::String (kept.addRatioBase)
                     + "/" + juce::String (kept.addRolloff)
                     + (kept.addOddOnly ? " odd" : " all")
                     + (kept.addNormalise ? " norm" : " raw"));
        }

        // --- an arc born on the bank layer is born with the card (U9g) --------
        //
        // Two doors make an arc without a dial being turned: a stroke drawn on the
        // layer, and a copy pasted onto it from another one. Both used to leave the
        // bank empty - and an empty bank is silent, so the Bank layer accepted work
        // the user could not hear. The rule is the one the PM voice follows: what the
        // card shows is what the arc is born with.
        {
            // The card is set from here on, so no row below inherits a value an
            // earlier row happened to leave behind.
            SelfTestAccess::bankCount (mc, 12.0);
            SelfTestAccess::bankBase (mc, 2.5);
            SelfTestAccess::bankRolloff (mc, 3.0);
            SelfTestAccess::bankOdd (mc, true);
            SelfTestAccess::bankNormalise (mc, false);
            check (SelfTestAccess::selectedArcCount (mc) == 0
                   && std::abs (dial (mi::Control::BankCount) - 12.0) < 1e-9
                   && std::abs (dial (mi::Control::BankBase) - 2.5) < 1e-9
                   && std::abs (dial (mi::Control::BankRolloff) - 3.0) < 1e-9
                   && switchOn (mi::Control::BankOdd)
                   && ! switchOn (mi::Control::BankNormalise),
                   "U9g the card holds the bank the birth rows are written against",
                   juce::String (dial (mi::Control::BankCount)) + " / "
                     + juce::String (dial (mi::Control::BankBase)) + " / "
                     + juce::String (dial (mi::Control::BankRolloff)));

            // A stroke the page did not have before, read back as the arc it made. An
            // arc that was not made has no mode and no partials, so no row below can
            // pass on an absence.
            auto draw = [&mc] {
                const int beforeCount = SelfTestAccess::pageArcCount (mc, 0);
                const bool ok = SelfTestAccess::strokeOnScore (
                                    mc, { { 0.5, 330.0 }, { 2.5, 660.0 } });
                return (ok && SelfTestAccess::pageArcCount (mc, 0) == beforeCount + 1)
                           ? SelfTestAccess::lastArcOnPage (mc) : upic::Arc {};
            };

            const auto born = draw();
            check (born.mode == 5 && born.addCount == 12
                   && std::abs (born.addRatioBase - 2.5) < 1e-9
                   && std::abs (born.addRolloff - 3.0) < 1e-9
                   && born.addOddOnly && ! born.addNormalise,
                   "U9g a stroke on the bank layer is born with the bank on show",
                   juce::String (born.mode) + " / " + juce::String (born.addCount)
                     + " / " + juce::String (born.addRatioBase) + " / "
                     + juce::String (born.addRolloff));

            // The card moved, so the next stroke moves with it - the alternative is a
            // layer that keeps birthing the bank that happened to be first.
            SelfTestAccess::bankCount (mc, 7.0);
            const auto second = draw();
            check (second.mode == 5 && second.addCount == 7 && second.id != born.id
                   && std::abs (second.addRatioBase - 2.5) < 1e-9,
                   "U9g the next stroke takes the bank the card moved to",
                   juce::String (second.addCount) + " partials, base "
                     + juce::String (second.addRatioBase));

            // The clamp is at the door, not in the widget: something that reaches the
            // score past the dial (a file, a later OSC message) cannot carry a bank the
            // voice would refuse.
            SelfTestAccess::pushBankVoice (mc, 100000, 1e9, -4.0, false, true);
            const auto clamped = draw();
            check (clamped.addCount == kMaxPartials
                   && std::abs (clamped.addRatioBase - kRatioMax) < 1e-9
                   && std::abs (clamped.addRolloff - kRolloffMin) < 1e-9
                   && ! clamped.addOddOnly && clamped.addNormalise,
                   "U9g the bank is clamped where it is pushed, not where it is shown",
                   juce::String (clamped.addCount) + " / "
                     + juce::String (clamped.addRatioBase) + " / "
                     + juce::String (clamped.addRolloff));

            // The other half of the rule: the fill is keyed to the layer, so an
            // oscillator stroke stays the empty bank it always was.
            SelfTestAccess::setMaterialMode (mc, 0);
            const auto osc = draw();
            check (osc.mode == 0 && osc.addCount == 0,
                   "U9g a stroke on the oscillator layer is still born with no bank",
                   juce::String (osc.mode) + " / " + juce::String (osc.addCount));

            // --- a copy pasted across layers takes the card ---------------------
            //
            // The paste is the second door: a copy made on the oscillator layer and
            // landed on the bank one has to sound, and a copy made here and landed
            // there has to keep its own partials. Selection does not survive a layer
            // change (ScoreEditor.cpp:456), so the copy is taken where the arc lives.
            SelfTestAccess::selectArcsAndSync (mc, { 2 });
            SelfTestAccess::copySelection (mc);
            SelfTestAccess::selectArcsAndSync (mc, {});
            SelfTestAccess::bankCount (mc, 30.0);
            SelfTestAccess::bankBase (mc, 4.0);
            SelfTestAccess::bankRolloff (mc, 0.25);
            SelfTestAccess::bankOdd (mc, false);
            SelfTestAccess::bankNormalise (mc, true);
            SelfTestAccess::setMaterialMode (mc, 5);
            const int beforePaste = SelfTestAccess::pageArcCount (mc, 0);
            SelfTestAccess::pasteArcsNow (mc);
            const auto pasted = SelfTestAccess::lastArcOnPage (mc);
            check (SelfTestAccess::pageArcCount (mc, 0) == beforePaste + 1
                   && pasted.mode == 5 && pasted.addCount == 30
                   && std::abs (pasted.addRatioBase - 4.0) < 1e-9
                   && std::abs (pasted.addRolloff - 0.25) < 1e-9
                   && ! pasted.addOddOnly && pasted.addNormalise,
                   "U9g a copy pasted onto the bank layer takes the bank on show",
                   juce::String (pasted.mode) + " / " + juce::String (pasted.addCount)
                     + " / " + juce::String (pasted.addRatioBase) + " / "
                     + juce::String (pasted.addRolloff));
        }

        // --- the assign door, entered by the tab (U9h-c) ----------------------
        //
        // "Assign to selected" writes the tab's material onto the arcs it is given,
        // and U9g put the bank's own fill behind it. Nothing entered that door by a
        // click until the tab existed, and the case it exists for is the file-born
        // bank: an arc with the bank's mode and none of its partials. The card reads
        // such an arc as its floor without rewriting it (U9g), and a dial writes only
        // what is already selected - so the door is the one thing that can make such
        // an arc sound. The last row is the guard that keeps the door inside the
        // layer: an oscillator arc cannot be selected on the bank tab at all, so the
        // button converts the arcs the user is looking at and no others.
        {
            check (mc.loadFromVar (juce::JSON::parse (
                       "{\"pages\":[{\"duration\":4,\"nextArcId\":4,\"arcs\":["
                       "{\"id\":1,\"mode\":5,"
                       "\"points\":[{\"t\":0,\"f\":220},{\"t\":2,\"f\":440}]},"
                       "{\"id\":2,\"mode\":0,"
                       "\"points\":[{\"t\":0,\"f\":330},{\"t\":2,\"f\":330}]},"
                       "{\"id\":3,\"mode\":5,\"addCount\":9,"
                       "\"points\":[{\"t\":0,\"f\":200},{\"t\":2,\"f\":200}]}]}]}")),
                   "U9h-c a page with an empty bank arc and an oscillator arc loads");

            // The door is the button's own click, not the mode setter the rows
            // above use: what U9h-a promised is that the bank is reached by a tab.
            SelfTestAccess::clickBankTab (mc);
            const int layer = SelfTestAccess::scoreLayerOf (mc);
            check (layer == 5 && SelfTestAccess::drawMatModeOf (mc) == 5
                   && SelfTestAccess::selectedArcCount (mc) == 0,
                   "U9h-c the bank tab is the door the assign rows are entered by",
                   juce::String (layer) + " is the layer the click left, "
                     + juce::String (SelfTestAccess::selectedArcCount (mc)) + " selected");

            SelfTestAccess::selectArcsAndSync (mc, { 1 });
            const double floorValue = dial (mi::Control::BankCount);
            const int beforeAssign = arc (1).addCount;
            check (beforeAssign == 0 && std::abs (floorValue - 1.0) < 1e-9,
                   "U9h-c an empty bank keeps its none and shows the card's floor",
                   juce::String (beforeAssign) + " on the arc, "
                     + juce::String (floorValue) + " on the dial");

            SelfTestAccess::clickAssign (mc);
            const auto assigned = arc (1);
            check (assigned.mode == 5 && assigned.addCount > 0
                   && assigned.addCount == (int) dial (mi::Control::BankCount)
                   && std::abs (assigned.addRatioBase - dial (mi::Control::BankBase)) < 1e-9
                   && std::abs (assigned.addRolloff - dial (mi::Control::BankRolloff)) < 1e-9
                   && assigned.addOddOnly == switchOn (mi::Control::BankOdd)
                   && assigned.addNormalise == switchOn (mi::Control::BankNormalise),
                   "U9h-c the assign door gives the arc the bank the card shows",
                   juce::String (beforeAssign) + " partials before, "
                     + juce::String (assigned.addCount) + " after");

            check (arc (3).addCount == 9,
                   "U9h-c the assign door leaves a bank arc it was not given alone",
                   juce::String (arc (3).addCount) + " partials on the unselected arc");

            SelfTestAccess::selectArcsAndSync (mc, { 1, 2 });
            const int selectable = SelfTestAccess::selectedArcCount (mc);
            SelfTestAccess::clickAssign (mc);
            const auto untouched = arc (2);
            check (selectable == 1 && untouched.mode == 0 && untouched.addCount == 0,
                   "U9h-c the bank layer's assign door reaches only the arcs the layer shows",
                   juce::String (selectable) + " of two selectable, arc 2 is mode "
                     + juce::String (untouched.mode) + " with "
                     + juce::String (untouched.addCount) + " partials");
        }

        // --- the generator's target list (U9h-d) ------------------------------
        //
        // The sidebar decides where a generated arc is born, and it kept its own
        // list of four materials: PM and the bank were absent from the options,
        // and the test door clamped any mode past them onto the last option - so
        // asking for the bank asked for Live. The apply path was never the problem
        // (MainComponentModel.cpp fills a PM card and calls applyBankVoice for a
        // bank), which is what makes this a reachable-materials bug rather than a
        // missing feature. The rows read the list off the control rather than off
        // a literal, so a sixth material fails here instead of silently not being
        // offered.
        // The set itself, read with no widget in sight. The generator's own test
        // door is behind GUERRERO_INTEGRATION (Source/MainComponent.h:2629), so
        // this row is the half of the rule the CI-shaped build can answer too -
        // without it, "the fifth material is not an integration feature" would be
        // a claim about a surface only the flagged build can reach.
        {
            const auto& modes = mi::canvasModes();
            const int want[5] = { 0, 1, 2, 3, 5 };
            bool setOk = (int) modes.size() == 5;
            juce::String setWhy;
            if (! setOk)
                setWhy = "the set has " + juce::String ((int) modes.size()) + " entries";
            for (int i = 0; setOk && i < 5; ++i)
                if (modes[(size_t) i] != want[i])
                {
                    setOk = false;
                    setWhy = "entry " + juce::String (i) + " is "
                        + juce::String (modes[(size_t) i]) + ", not "
                        + juce::String (want[i]);
                }
            for (int i = 0; setOk && i < 5; ++i)
            {
                const juce::String n (mi::describe (modes[(size_t) i]).name);
                if (n.isEmpty())
                {
                    setOk = false;
                    setWhy = "mode " + juce::String (modes[(size_t) i]) + " has no tab name";
                    break;
                }
                for (int j = 0; j < i; ++j)
                    if (n == juce::String (mi::describe (modes[(size_t) j]).name))
                    {
                        setOk = false;
                        setWhy = "\"" + n + "\" names two materials";
                        break;
                    }
            }
            check (setOk, "U9d the material set a surface walks is five and skips 4",
                   setWhy.isNotEmpty() ? setWhy : juce::String ("0/1/2/3/5, each named"));
        }

#if GUERRERO_INTEGRATION
        {
            auto& sb = HostTestAccess::generatorSidebar (mc);
            const auto& modes = mi::canvasModes();

            bool named = true;
            juce::String why;
            const auto captions = sb.targetOptionsForTest();
            if (captions.isEmpty() || captions.size() != (int) modes.size() + 1
                || captions[0] != "Current tab")
            {
                named = false;
                why = juce::String (captions.size()) + " options, first is \""
                    + (captions.isEmpty() ? juce::String ("<none>") : captions[0]) + "\"";
            }
            for (int i = 0; named && i < (int) modes.size(); ++i)
            {
                const juce::String want (mi::describe (modes[(size_t) i]).name);
                if (captions[i + 1] != want)
                {
                    named = false;
                    why = "option " + juce::String (i + 1) + " is \"" + captions[i + 1]
                        + "\", the tab calls it \"" + want + "\"";
                }
            }
            check (named, "U9d the generator offers the materials the canvas can hold",
                   why.isNotEmpty() ? why : juce::String (captions.size()) + " targets");

            bool maps = true;
            juce::String misread;
            for (int i = 0; i < (int) modes.size(); ++i)
            {
                sb.setTargetForTest (modes[(size_t) i], false);
                if (sb.targetMode() != modes[(size_t) i])
                {
                    maps = false;
                    misread = "asked for mode " + juce::String (modes[(size_t) i])
                        + ", the field reads back " + juce::String (sb.targetMode());
                }
            }
            check (maps, "U9d each generator target names the mode it places", misread);

            // 4 is GENDYN on a host voice and no arc, so it must not be a target.
            // The old door answered it by picking the last option; now the request
            // has no option and the field stays on the strip's own material.
            sb.setTargetForTest (4, false);
            check (sb.targetMode() == -1,
                   "U9d the generator cannot be asked for a mode the canvas cannot hold",
                   "mode 4 reads back " + juce::String (sb.targetMode()));

            // The sidebar's own path, not the legacy Generate action: a preview is
            // built while the panel is open (MainComponentModel.cpp:2180) and Apply
            // clears it again (:2443), so the target is set the way a composer sets
            // it - with notification, through the listener at MainComponent.cpp:150.
            SelfTestAccess::showGeneratorSidebar (mc, 0);
            sb.setTargetForTest (5, true);
            const int previewed = SelfTestAccess::generatorPreviewArcCount (mc);
            const int beforeCount = (int) HostTestAccess::page (mc, 0).arcs.size();
            const bool applied = SelfTestAccess::applyGeneratorSidebar (mc);
            const auto& page = HostTestAccess::page (mc, 0);
            bool born = applied && (int) page.arcs.size() == beforeCount + previewed
                        && previewed > 0;
            juce::String bornWhy;
            for (int i = beforeCount; born && i < (int) page.arcs.size(); ++i)
                if (page.arcs[(size_t) i].mode != 5 || page.arcs[(size_t) i].addCount <= 0)
                {
                    born = false;
                    bornWhy = "arc " + juce::String (page.arcs[(size_t) i].id)
                        + " is mode " + juce::String (page.arcs[(size_t) i].mode)
                        + " with " + juce::String (page.arcs[(size_t) i].addCount) + " partials";
                }
            check (born,
                   "U9d the generator can place an arc on the bank with the bank the card shows",
                   juce::String (previewed) + " previewed, "
                     + juce::String ((int) page.arcs.size() - beforeCount) + " inserted"
                     + (bornWhy.isNotEmpty() ? " / " + bornWhy : juce::String()));

            // And the other half of the same rule: with the target on "Current tab"
            // the arc is born where the strip is, not where the last row left it.
            // The target is set with notification because Apply emptied the preview
            // above, and only a change asks the open panel to build it again.
            SelfTestAccess::clickOscTab (mc);
            sb.setTargetForTest (-1, true);
            const int again = SelfTestAccess::generatorPreviewArcCount (mc);
            const int beforeOsc = (int) HostTestAccess::page (mc, 0).arcs.size();
            const bool oscApplied = SelfTestAccess::applyGeneratorSidebar (mc);
            const auto& afterOsc = HostTestAccess::page (mc, 0);
            bool followed = oscApplied && again > 0
                            && (int) afterOsc.arcs.size() == beforeOsc + again;
            juce::String followedWhy;
            for (int i = beforeOsc; followed && i < (int) afterOsc.arcs.size(); ++i)
                if (afterOsc.arcs[(size_t) i].mode != 0)
                {
                    followed = false;
                    followedWhy = " / arc " + juce::String (afterOsc.arcs[(size_t) i].id)
                        + " is mode " + juce::String (afterOsc.arcs[(size_t) i].mode);
                }
            check (followed,
                   "U9d a generator target of the current tab follows the strip",
                   juce::String (again) + " previewed, "
                     + juce::String ((int) afterOsc.arcs.size() - beforeOsc)
                     + " inserted" + followedWhy);
        }
#endif
    }
}
