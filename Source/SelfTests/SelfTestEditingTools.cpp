#include "HostTestAccess.h"
#include "../ExactValue.h"
#include <JuceHeader.h>
#include "SelfTest.h"
#include "SelfTestAccess.h"
#include "../ScoreEditor.h"
#include "../ArcCodec.h"
#include "../PageCodec.h"
#include "../ScoreEditingTools.h"
#include "../FreqSpace.h"     // U7: the grain a parked pen inherits from the page
#include "../ScoreGestureTheme.h"

#include <array>
#include <cmath>

//==============================================================================
// R5.4 (the review's R046, section 24): the editing tools - the contract.
//
// The score canvas's mouse handlers hold a condition for every drawing mode:
// the freehand stroke, the straight line, the sine stroke, the selection, the
// marquee, the move, the erase, the zone, the scrub. The review asks for an
// explicit tool controller instead:
//
//   "Rather than allowing mouse handlers to accumulate conditions for every
//    drawing mode, create an explicit tool controller." (section 24)
//
// This suite is the editing tools' contract, and it comes before the move, as
// every phase in this wave does. It pins what the tools do today:
//
// - the freehand stroke: one arc per drag, the points sorted by time, the
//   release's point part of the stroke, the stroke clipped to the page, the
//   stroke's simplification (and the fine mode's exemption from it), the
//   refusal of a stroke that is too short, the current material, the layer,
//   and the stroke staying temporary until the release;
// - the undo transaction: one labelled transaction per gesture;
// - the sine stroke: one arc, and the sine's wobble around the line;
// - the line: one arc that follows the drag, and its own label;
// - the erase: the arc under the cursor is deleted, and nothing else;
// - the selection: a click selects, a ctrl-click toggles, a shift-click adds,
//   the marquee takes the arcs inside it, and a click on empty space clears;
// - the move: a selected arc follows the pointer;
// - the zone: a drag draws a zone, and a click takes the one under it;
// - the scrub: the centre band scrubs with any tool, and draws nothing.
//
// The suite drives the editor with synthesised mouse events, the way the
// app's own UI tests do it.

namespace
{
    struct Rig
    {
        std::vector<upic::Waveform> waves;
        upic::Page page;
        double playhead = 0.0;
        juce::CriticalSection lock;
        ScoreEditor ed;

        // The gesture's bookkeeping, watched by the suite.
        int editsStarted = 0;
        int editsEnded = 0;
        juce::String lastLabel;
        juce::String lastNotice;

        Rig()
        {
            waves.emplace_back (7, "Red", juce::Colours::red);
            page.durationSec = 8.0;

            ed.setModelLock (&lock);
            ed.bind (&page, &waves, &playhead, nullptr);
            ed.setSize (800, 400);

            ed.onEditStart = [this] (const juce::String& what)
            {
                ++editsStarted;
                lastLabel = what;
            };
            ed.onEditEnd = [this] { ++editsEnded; };
            ed.onNotice = [this] (const juce::String& what) { lastNotice = what; };
        }

        // An arc with one point, in the osc layer.
        void addPointArc (int id, double t, double freq)
        {
            upic::Arc a;
            a.id = id;
            a.mode = 0;
            a.waveformId = 7;
            a.points = { { t, freq } };
            page.arcs.push_back (a);
        }
    };

    // The pointer's events, the way the app's own UI tests do it.
    juce::MouseEvent event (ScoreEditor& ed, juce::Point<float> pos,
                             juce::ModifierKeys mods, bool dragged,
                             juce::Point<float> downPos, int clickCount = 1)
    {
        const auto now = juce::Time::getCurrentTime();
        const auto src = juce::Desktop::getInstance().getMainMouseSource();
        return juce::MouseEvent (src, pos, mods, 1.0f,
                                 0.0f, 0.0f, 0.0f, 0.0f, &ed, &ed, now, downPos, now, clickCount, dragged);
    }

    void down (Rig& rig, juce::Point<float> pos,
               juce::ModifierKeys mods = juce::ModifierKeys())
    {
        rig.ed.mouseDown (event (rig.ed, pos, mods, false, pos));
    }

    void drag (Rig& rig, juce::Point<float> pos, juce::Point<float> downPos,
               juce::ModifierKeys mods = juce::ModifierKeys())
    {
        rig.ed.mouseDrag (event (rig.ed, pos, mods, true, downPos));
    }

    void up (Rig& rig, juce::Point<float> pos, juce::Point<float> downPos,
             juce::ModifierKeys mods = juce::ModifierKeys())
    {
        rig.ed.mouseUp (event (rig.ed, pos, mods, false, downPos));
    }

    // D1: a complete click (press and release at the same spot), optionally
    // with modifiers and a multi-click count (2 = the second click of a
    // double-click).
    void click (Rig& rig, juce::Point<float> pos,
                juce::ModifierKeys mods = juce::ModifierKeys(), int clickCount = 1)
    {
        rig.ed.mouseDown (event (rig.ed, pos, mods, false, pos, clickCount));
        rig.ed.mouseUp (event (rig.ed, pos, mods, false, pos, clickCount));
    }

    bool key (Rig& rig, int keyCode)
    {
        return rig.ed.keyPressed (juce::KeyPress (keyCode, juce::ModifierKeys(), 0));
    }
}

void upic::runEditingToolChecks (SelfTest& t)
{
    auto check = [&t] (bool ok, const juce::String& name, const juce::String& detail = {})
    {
        t.check (ok, name, detail);
    };

    // --- the freehand stroke -------------------------------------------------
    {
        Rig rig;
        rig.ed.setTool (ScoreEditor::Draw);

        const juce::Point<float> p0 (100.0f, 100.0f);
        const juce::Point<float> p1 (200.0f, 120.0f);
        const juce::Point<float> p2 (300.0f, 140.0f);

        down (rig, p0);
        check (rig.page.arcs.empty(),
               "R5.4 the stroke stays temporary until the release",
               juce::String (rig.page.arcs.size()));

        drag (rig, p1, p0);
        check (rig.page.arcs.empty(),
               "R5.4 the stroke is not committed while the pointer moves",
               juce::String (rig.page.arcs.size()));

        up (rig, p2, p0);

        check (rig.page.arcs.size() == 1,
               "R5.4 a freehand drag makes one arc",
               juce::String (rig.page.arcs.size()));

        if (rig.page.arcs.size() == 1)
        {
            const auto& a = rig.page.arcs.front();
            bool sorted = true;
            for (size_t i = 1; i < a.points.size(); ++i)
                if (a.points[i].t < a.points[i - 1].t) sorted = false;
            check (sorted, "R5.4 the freehand arc's points are sorted by time");

            bool onPage = ! a.points.empty();
            for (const auto& p : a.points)
                if (p.t < -1e-9 || p.t > rig.page.durationSec + 1e-9
                    || p.freq < upic::kMinFreq - 1e-6 || p.freq > upic::kMaxFreq + 1e-6)
                    onPage = false;
            check (onPage, "R5.4 the freehand arc's points stay on the page");

            const double releaseT = rig.ed.xToTime (p2.x);
            check (a.points.size() >= 2
                   && std::abs (a.points.back().t - releaseT) < 0.02,
                   "R5.4 the release's point is part of the stroke",
                   juce::String (a.points.empty() ? -1.0 : a.points.back().t, 4)
                       + " vs " + juce::String (releaseT, 4));

            bool fullPressure = ! a.points.empty();
            for (const auto& p : a.points)
                if (std::abs (p.i - 1.0f) > 1e-6f) fullPressure = false;
            check (fullPressure,
                   "R5.4 the stroke's points carry the pressure (none here)",
                   a.points.empty() ? juce::String ("no points")
                                    : juce::String (a.points.front().i, 3));
        }

        check (rig.editsStarted == 1 && rig.editsEnded == 1,
               "R5.4 a freehand drag is one undo transaction",
               juce::String (rig.editsStarted) + " / " + juce::String (rig.editsEnded));

        check (rig.lastLabel == "Draw",
               "R5.4 the freehand transaction is labelled",
               rig.lastLabel);

        check (rig.ed.getSelectedArc() == (rig.page.arcs.empty() ? -1 : rig.page.arcs.front().id),
               "R5.4 the new arc is the selection",
               juce::String (rig.ed.getSelectedArc()));
    }

    // --- the stroke's material ------------------------------------------------
    {
        Rig rig;
        rig.ed.setTool (ScoreEditor::Draw);
        rig.ed.setCurrentVoice (7, 3, 0.5f, 0, 1, 440.0);

        const juce::Point<float> p0 (100.0f, 100.0f);
        const juce::Point<float> p1 (300.0f, 140.0f);
        down (rig, p0);
        drag (rig, p1, p0);
        up (rig, p1, p0);

        check (rig.page.arcs.size() == 1
               && rig.page.arcs.front().waveformId == 7
               && rig.page.arcs.front().envelopeId == 3
               && std::abs (rig.page.arcs.front().intensity - 0.5f) < 1e-6f,
               "R5.4 the stroke keeps the current material",
               rig.page.arcs.empty() ? juce::String ("no arc")
                                     : juce::String (rig.page.arcs.front().waveformId) + " / "
                                         + juce::String (rig.page.arcs.front().envelopeId));
    }

    // --- the label the stroke is drawn under (U10) ---------------------------
    // The machine's label - wave, envelope, dynamic - was chosen before the
    // line existed, and its intensity came from the ppp...fff list rather than
    // off a dial. So the list is a table the model owns, and a stroke drawn
    // under a name is born with that name's level.
    {
        bool listOk = upic::dynamics::count() == 8
                   && std::string (upic::dynamics::name (0)) == "ppp"
                   && std::string (upic::dynamics::name (7)) == "fff";
        bool monotonic = true, named = true;
        for (int i = 1; i < upic::dynamics::count(); ++i)
        {
            if (! (upic::dynamics::level (i) > upic::dynamics::level (i - 1))) monotonic = false;
            if (upic::dynamics::name (i)[0] == '\0') named = false;
        }
        for (int i = 0; i < upic::dynamics::count(); ++i)
            if (upic::dynamics::indexOf (upic::dynamics::level (i)) != i) named = false;
        check (listOk && monotonic && named,
               "U10 the dynamic list is the machine's eight names, quietest first",
               juce::String (upic::dynamics::count ()) + " names");
        check (upic::dynamics::indexOf (0.5) == upic::dynamics::kContinuous
                   && std::abs (upic::dynamics::snap (0.62f)
                                - (float) upic::dynamics::level (4)) < 1e-6f,
               "U10 a level between the names is not a name, and snaps to the nearest",
               juce::String (upic::dynamics::nameFor (0.5)));
    }

    // --- the eight numbers are the app's, not the machine's (U10b) -----------
    // Médigue gives the list of names (:129, 134) and no table of levels; Barrett
    // (:349) says the board's intensity scale was not calibrated in decibels and
    // that an arc's intensity could not be gauged before it was drawn. So the
    // spacing in upic::dynamics::level is a convention this app chose. These rows
    // do not argue for it - they pin it, so that changing the table reads as a
    // decision about the scores already saved rather than as a correction towards
    // the machine. An arc stores the float, so a moved table silently turns the
    // names on old strokes into hand-set levels.
    {
        bool even = std::abs (upic::dynamics::level (0) - 0.10) < 1e-9
                 && std::abs (upic::dynamics::level (7) - 1.00) < 1e-9;
        for (int i = 1; i < upic::dynamics::count() && even; ++i)
        {
            const double gap = upic::dynamics::level (i) - upic::dynamics::level (i - 1);
            if (! (gap > 0.119 && gap < 0.131)) even = false;
        }
        check (even,
               "U10b the eight levels are the app's own evenly-spaced convention",
               juce::String (upic::dynamics::level (0)) + " .. "
                   + juce::String (upic::dynamics::level (7)));

        // The dial writes its own 1/100th into a float, and the arc stores a float.
        // A name whose level did not survive that round trip would label the stroke
        // at its birth and read back as "continuous" forever after.
        bool survives = true;
        for (int i = 0; i < upic::dynamics::count(); ++i)
            if (upic::dynamics::indexOf ((double) (float) upic::dynamics::level (i)) != i)
                survives = false;
        check (survives,
               "U10b a name's level survives the arc's float and still reads as the name",
               juce::String (upic::dynamics::nameFor ((double) (float) upic::dynamics::level (3))));
    }
    {
        const std::string under = upic::materialLabel ("Sine", "AD",
                                                       upic::dynamics::level (4));
        const std::string byHand = upic::materialLabel ("Sine", "AD", 0.5);
        check (under == "Sine / AD / mf",
               "U10 the label names the material in words",
               juce::String (under));
        check (byHand == "Sine / AD / 50%",
               "U10 a level set by hand is read, not named",
               juce::String (byHand));
    }
    {
        Rig rig;
        rig.ed.setTool (ScoreEditor::Draw);
        rig.ed.setCurrentVoice (2, 1, 0.8f, 0, 1, 440.0);
        check (rig.ed.getCurrentDynamic() == upic::dynamics::kContinuous,
               "U10 a dial level leaves the pending stroke unnamed");

        rig.ed.setCurrentDynamic (1);              // "pp"
        const juce::Point<float> p0 (100.0f, 100.0f);
        const juce::Point<float> p1 (300.0f, 140.0f);
        down (rig, p0);
        drag (rig, p1, p0);
        up (rig, p1, p0);

        check (! rig.page.arcs.empty()
                   && upic::exactlyEqual (rig.page.arcs.front().intensity
                         , (float) upic::dynamics::level (1))
                   && upic::dynamics::indexOf (rig.page.arcs.front().intensity) == 1,
               "U10 a stroke drawn under a name carries that name's level",
               rig.page.arcs.empty()
                   ? juce::String ("no arc")
                   : juce::String (rig.page.arcs.front().intensity, 3)
                         + " vs " + juce::String ((float) upic::dynamics::level (1), 3));

        // and a dial level still draws exactly what the dial says
        Rig hand;
        hand.ed.setTool (ScoreEditor::Draw);
        hand.ed.setCurrentVoice (2, 1, 0.53f, 0, 1, 440.0);
        down (hand, p0);
        drag (hand, p1, p0);
        up (hand, p1, p0);
        check (! hand.page.arcs.empty()
                   && std::abs (hand.page.arcs.front().intensity - 0.53f) < 1e-6f,
               "U10 a stroke drawn without a name keeps the dial's level",
               hand.page.arcs.empty()
                   ? juce::String ("no arc")
                   : juce::String (hand.page.arcs.front().intensity, 3));
    }

    // --- the selection, stepped by keyboard (U11) -----------------------------
    // A blind workshop moves through the page by ear: the arrows step the
    // selection from arc to arc, and the canvas says the one that lands.
    {
        Rig rig;
        rig.ed.setTool (ScoreEditor::Draw);
        rig.ed.setCurrentVoice (2, 1, 0.8f, 0, 1, 440.0);
        const juce::Point<float> a0 (100.0f, 120.0f), a1 (240.0f, 160.0f);
        const juce::Point<float> b0 (420.0f, 220.0f), b1 (560.0f, 260.0f);
        down (rig, a0); drag (rig, a1, a0); up (rig, a1, a0);
        down (rig, b0); drag (rig, b1, b0); up (rig, b1, b0);
        check (rig.page.arcs.size() == 2,
               "U11 the stepping test has two arcs to walk",
               juce::String ((int) rig.page.arcs.size()));

        const juce::ModifierKeys ctrl (juce::ModifierKeys::ctrlModifier);
        const auto step = [&rig, ctrl] (int code)
        { return rig.ed.keyPressed (juce::KeyPress (code, ctrl, 0)); };
        const auto landed = [&rig]
        { return rig.ed.getSelectedArc(); };
        const int firstId = rig.page.arcs.empty() ? -1 : rig.page.arcs.front().id;

        rig.ed.setSelectedArc (-1);
        const bool fwd = step (juce::KeyPress::rightKey);
        check (rig.page.arcs.size() == 2 && fwd && landed() == firstId,
               "U11 Ctrl+Right takes the first arc when none is chosen",
               juce::String (fwd ? 1 : 0) + ", arc " + juce::String (landed()));
        check (rig.page.arcs.size() == 2
                   && rig.ed.accessibilityReading()
                        == upic::arcReading (rig.page.arcs.front()),
               "U11 the canvas says the arc the selection landed on",
               rig.ed.accessibilityReading());

        if (rig.page.arcs.size() == 2)
        {
            step (juce::KeyPress::rightKey);
            check (landed() == rig.page.arcs[1].id,
                   "U11 Ctrl+Right walks to the next arc in time order",
                   juce::String (landed()));
            check (step (juce::KeyPress::leftKey) && landed() == firstId,
                   "U11 Ctrl+Left walks back");
            rig.ed.setSelectedArc (firstId);
            check (! step (juce::KeyPress::leftKey) && landed() == firstId,
                   "U11 the first arc has nowhere further back to go",
                   juce::String (landed()));
        }

        // --- the pen as instrument (U7), parked on the same page ---------------
        // The machine's pen was its only controller, and a pen parked on an arc
        // sustained it (McCormack :129-131). The two halves the clone can ship
        // are decided without a device at all: what a hovering pen sounds, and
        // where a press lands. The arc's points are set rather than left to the
        // stroke's snapping, so every expectation below is a number the test chose.
        using PK = ScoreEditor::PointerKind;
        const bool parkable = rig.page.arcs.size() == 2
                                  && rig.page.arcs.front().points.size() >= 2;
        check (parkable, "U7 the hovering test has an arc to park on",
               juce::String ((int) rig.page.arcs.size()));

        // What the canvas asks the host to sound, recorded rather than played.
        int calls = 0, stops = 0;
        double lastHz = -1.0;
        float lastLevel = -1.0f;
        rig.ed.onDrawingTone = [&calls, &stops, &lastHz, &lastLevel] (double hz, float level)
        {
            ++calls;
            if (hz <= 0.0) ++stops;
            lastHz = hz; lastLevel = level;
        };
        rig.ed.setLiveAudition (true);
        const juce::Point<float> emptyPaper (700.0f, 60.0f);
        // Hovering away and back is how the suite clears the tone: the pen's tone
        // is one channel, and it is throttled while it holds.
        const auto park = [&rig, &emptyPaper] (juce::Point<float> p)
        { rig.ed.penHover (PK::pen, emptyPaper);
          return rig.ed.penHover (PK::pen, p); };

        if (parkable)
        {
            auto& arc = rig.page.arcs.front();
            const double t0 = arc.points.front().t, t1 = arc.points.back().t;
            arc.points = { { t0, 880.0, 0.9f }, { t1, 550.0, 0.4f } };
            arc.intensity = 0.8f;
            const juce::Point<float> onArc
            {
                0.5f * (rig.ed.timeToX (t0) + rig.ed.timeToX (t1)),
                0.5f * (rig.ed.freqToY (880.0) + rig.ed.freqToY (550.0))
            };
            // Halfway along a segment that is straight in log2 pitch the arc
            // reads the geometric mean of its ends; its pressure curve, which is
            // straight in time, reads the arithmetic one.
            const double midHz = std::sqrt (880.0 * 550.0);

            rig.playhead = 3.25;
            const bool sounded = park (onArc);
            check (sounded && lastHz > 0.0,
                   "U7 a pen parked on an arc holds that note",
                   juce::String (lastHz, 1) + " Hz");
            check (std::abs (lastHz - midHz) < 0.5,
                   "U7 the parked pen sounds the arc's own pitch at that moment",
                   juce::String (lastHz, 2) + " vs " + juce::String (midHz, 2));
            check (std::abs (lastLevel - 0.52f) < 2e-3f,
                   "U7 the parked pen takes the arc's own level",
                   juce::String (lastLevel, 3) + " vs 0.520");
            check (upic::exactlyEqual (rig.playhead, 3.25),
                   "U7 hovering the pen does not move the transport",
                   juce::String (rig.playhead, 3));

            // The pen sustains the curve, it does not audition a height: parked
            // eight pixels above the line - still inside the arc's grab band - the
            // note is the arc's rather than the row's.
            const juce::Point<float> above (onArc.x, onArc.y - 8.0f);
            park (above);
            check (std::abs (lastHz - midHz) < 0.5
                       && rig.ed.yToFreq (above.y) > lastHz + 5.0,
                   "U7 a pen parked above the line still sounds the line",
                   juce::String (lastHz, 1) + " Hz, row "
                       + juce::String (rig.ed.yToFreq (above.y), 1));

            // The page's grain is in the reading because it is in the sound (U9):
            // a parked pen says the pitch the page would play, not the one drawn.
            rig.page.pitchGrain = 48;
            const double stepped = upic::applyTemperament (midHz, 48, upic::kDefaultRefFreq);
            park (onArc);
            check (std::abs (lastHz - stepped) < 1e-3 && std::abs (stepped - midHz) > 1e-6,
                   "U7 a grained page lends its staircase to the hovering pen",
                   juce::String (lastHz, 2) + " vs " + juce::String (midHz, 2));
            rig.page.pitchGrain = 0;

            // U9's order again: the grain steps the drawn curve, then the arc's
            // own level multiplies in - so 0.65 becomes 2/3 and lands at 0.533.
            rig.page.ampGrain = 4;
            const float grained = upic::applyAmplitudeGrain (0.65f, 4) * 0.8f;
            park (onArc);
            check (std::abs (lastLevel - grained) < 2e-3f && std::abs (grained - 0.52f) > 1e-3f,
                   "U7 the parked pen is levelled by the page's amplitude grain",
                   juce::String (lastLevel, 3) + " vs " + juce::String (grained, 3));
            rig.page.ampGrain = 0;

            // Lift the pen off the arc and the held note has to go with it.
            park (onArc);
            const int heldStops = stops;
            const auto nowhere = rig.ed.penHoverAt (emptyPaper);
            const bool silent = rig.ed.penHover (PK::pen, emptyPaper);
            check (! nowhere.sounds && nowhere.arcId == -1 && ! silent && stops > heldStops,
                   "U7 a pen over empty paper has nothing to hold and the tone stops",
                   juce::String (nowhere.arcId) + ", " + juce::String (stops - heldStops));
            check (! rig.ed.penHover (PK::mouse, onArc),
                   "U7 a mouse parked on an arc stays silent");

            const int before = calls;
            rig.ed.setLiveAudition (false);
            check (! park (onArc) && calls == before,
                   "U7 the pen's hover obeys the live audition switch");
            rig.ed.setLiveAudition (true);
            rig.ed.setPenInstrument (false);
            check (! park (onArc) && calls == before,
                   "U7 the pen instrument can be turned off");
            rig.ed.setPenInstrument (true);

            // The handler itself: a real move event from the mouse source must
            // not sound anything, because it is not a pen.
            rig.ed.mouseMove (event (rig.ed, onArc, juce::ModifierKeys (), false, onArc));
            check (calls == before,
                   "U7 a hovering mouse through the handler asks for no tone",
                   juce::String (calls - before));
        }

        // The tablet's field is the page: a pen that touches the margin lands on
        // the paper, and a press off the canvas is still nothing.
        const auto inside = rig.ed.penLandingFor (juce::Point<float> (200.0f, 150.0f));
        const auto margin = rig.ed.penLandingFor (juce::Point<float> (2.0f, 200.0f));
        const auto offscreen = rig.ed.penLandingFor (juce::Point<float> (900.0f, 200.0f));
        check (inside == juce::Point<float> (200.0f, 150.0f),
               "U7 a pen inside the page lands where it touched");
        check (margin.getX() >= 6.0f - 1e-4f && margin.getX() <= 6.0f + 1e-4f
                   && upic::exactlyEqual (margin.getY(), 200.0f),
               "U7 a pen in the margin lands on the page's edge",
               juce::String (margin.getX (), 1) + ", " + juce::String (margin.getY (), 1));
        check (offscreen == juce::Point<float> (900.0f, 200.0f),
               "U7 a pen off the canvas lands nowhere new");
    }

    {
        using PK = ScoreEditor::PointerKind;
        check (ScoreEditor::classifyPointer (true, false) == PK::pen
                   && ScoreEditor::classifyPointer (false, true) == PK::touch
                   && ScoreEditor::classifyPointer (false, false) == PK::mouse,
               "U7 the canvas tells a pen from a finger and a mouse");
        check (ScoreEditor::classifyPointer (true, true) == PK::pen,
               "U7 a pen on a screen tablet is still the pen");
    }

    {
        Rig rig;
        rig.ed.setTool (ScoreEditor::Draw);
        rig.ed.setLayer (1);   // the sample layer

        const juce::Point<float> p0 (100.0f, 100.0f);
        const juce::Point<float> p1 (300.0f, 140.0f);
        down (rig, p0);
        drag (rig, p1, p0);
        up (rig, p1, p0);

        check (rig.page.arcs.size() == 1 && rig.page.arcs.front().mode == 1,
               "R5.4 the stroke's arc belongs to the layer it was drawn in",
               rig.page.arcs.empty() ? juce::String ("no arc")
                                     : juce::String (rig.page.arcs.front().mode));
    }

    // --- the stroke's simplification ------------------------------------------
    {
        Rig rig;
        rig.ed.setTool (ScoreEditor::Draw);
        rig.ed.setSnap (false);   // the pitch is free, so the shape is the shape

        const juce::Point<float> p0 (100.0f, 100.0f);
        const juce::Point<float> p1 (200.0f, 120.0f);
        const juce::Point<float> p2 (300.0f, 140.0f);
        down (rig, p0);
        drag (rig, p1, p0);
        up (rig, p2, p0);

        check (rig.page.arcs.size() == 1 && rig.page.arcs.front().points.size() == 2,
               "R5.4 a straight drag is simplified to its two ends",
               rig.page.arcs.empty() ? juce::String ("no arc")
                                     : juce::String (rig.page.arcs.front().points.size()));
    }

    {
        Rig rig;
        rig.ed.setTool (ScoreEditor::Draw);
        rig.ed.setSnap (false);
        rig.ed.setFineDrawing (true);   // the fine mode skips the simplification

        const juce::Point<float> p0 (100.0f, 100.0f);
        const juce::Point<float> p1 (200.0f, 120.0f);
        const juce::Point<float> p2 (300.0f, 140.0f);
        down (rig, p0);
        drag (rig, p1, p0);
        up (rig, p2, p0);

        check (rig.page.arcs.size() == 1 && rig.page.arcs.front().points.size() == 3,
               "R5.4 the fine mode keeps every sampled point",
               rig.page.arcs.empty() ? juce::String ("no arc")
                                     : juce::String (rig.page.arcs.front().points.size()));
    }

    {
        Rig rig;
        rig.ed.setTool (ScoreEditor::Draw);
        rig.ed.setSnap (false);

        // tiny steps: the pointer moves, but not far enough to be a new point
        const juce::Point<float> p0 (100.0f, 100.0f);
        down (rig, p0);
        for (int i = 1; i <= 20; ++i)
            drag (rig, { 100.0f + (float) i, 100.0f }, p0);
        up (rig, { 120.0f, 100.0f }, p0);

        check (rig.page.arcs.size() == 1 && rig.page.arcs.front().points.size() <= 2,
               "R5.4 a stroke of tiny steps keeps few points",
               rig.page.arcs.empty() ? juce::String ("no arc")
                                     : juce::String (rig.page.arcs.front().points.size()));
    }

    // --- the stroke that is too short -----------------------------------------
    {
        Rig rig;
        rig.ed.setTool (ScoreEditor::Draw);

        const juce::Point<float> p0 (100.0f, 100.0f);
        down (rig, p0);
        up (rig, p0, p0);

        check (rig.page.arcs.empty(),
               "R5.4 a stroke that is too short makes no arc",
               juce::String (rig.page.arcs.size()));

        check (rig.lastNotice == "The stroke is too short to draw",
               "R5.4 the short stroke says so",
               rig.lastNotice);
    }

    // --- the stroke that is cancelled ------------------------------------------
    {
        Rig rig;
        rig.ed.setTool (ScoreEditor::Draw);

        const juce::Point<float> p0 (100.0f, 100.0f);
        down (rig, p0);
        drag (rig, { 200.0f, 120.0f }, p0);
        rig.ed.setLayer (1);   // switching the layer cancels the gesture
        up (rig, { 200.0f, 120.0f }, p0);

        check (rig.page.arcs.empty(),
               "R5.4 switching the layer cancels the stroke",
               juce::String (rig.page.arcs.size()));
    }

    // --- the sine stroke -------------------------------------------------------
    {
        Rig rig;
        rig.ed.setTool (ScoreEditor::SineStroke);
        rig.ed.setSnap (false);
        rig.ed.setFineDrawing (true);   // every sampled point, so the sine has room

        const juce::Point<float> p0 (100.0f, 100.0f);
        down (rig, p0);
        for (int i = 1; i <= 10; ++i)
            drag (rig, { 100.0f + 30.0f * (float) i,
                         100.0f + 60.0f * (float) std::sin (juce::MathConstants<double>::pi * i / 10.0) }, p0);
        up (rig, { 400.0f, 100.0f }, p0);

        check (rig.page.arcs.size() == 1,
               "R5.4 the sine stroke makes one arc",
               juce::String (rig.page.arcs.size()));

        if (rig.page.arcs.size() == 1 && rig.page.arcs.front().points.size() >= 4)
        {
            const auto& pts = rig.page.arcs.front().points;
            const double l0 = std::log2 (juce::jmax (1.0, pts.front().freq));
            double maxDev = 0.0;
            for (const auto& p : pts)
                maxDev = juce::jmax (maxDev, std::abs (std::log2 (juce::jmax (1.0, p.freq)) - l0));
            check (maxDev > 0.05,
                   "R5.4 the sine stroke wobbles around the line",
                   juce::String (maxDev, 3) + " octaves");
            check (maxDev < 0.3,
                   "R5.4 the sine stroke wobbles gently",
                   juce::String (maxDev, 3) + " octaves");
        }
        else
        {
            check (false, "R5.4 the sine stroke wobbles around the line",
                   "the arc has too few points");
            check (false, "R5.4 the sine stroke wobbles gently",
                   "the arc has too few points");
        }
    }

    // --- the line --------------------------------------------------------------
    {
        Rig rig;
        rig.ed.setTool (ScoreEditor::Line);

        const juce::Point<float> p0 (100.0f, 100.0f);
        const juce::Point<float> p1 (300.0f, 140.0f);
        down (rig, p0);
        check (rig.page.arcs.empty(),
               "R5.4 the line stays temporary until the release",
               juce::String (rig.page.arcs.size()));
        drag (rig, p1, p0);
        up (rig, p1, p0);

        check (rig.page.arcs.size() == 1,
               "R5.4 a line drag makes one arc",
               juce::String (rig.page.arcs.size()));

        if (rig.page.arcs.size() == 1)
        {
            const auto& pts = rig.page.arcs.front().points;
            const double t0 = rig.ed.xToTime (p0.x);
            const double t1 = rig.ed.xToTime (p1.x);
            check (pts.size() >= 2
                   && std::abs (pts.front().t - t0) < 0.02
                   && std::abs (pts.back().t - t1) < 0.02,
                   "R5.4 the line's arc runs from the drag's start to its end",
                   pts.empty() ? juce::String ("no points")
                               : juce::String (pts.front().t, 3) + " .. "
                                   + juce::String (pts.back().t, 3));

            check (pts.size() > 2,
                   "R5.4 the line's arc is subdivided along the drag",
                   juce::String (pts.size()));
        }

        check (rig.editsStarted == 1 && rig.editsEnded == 1 && rig.lastLabel == "Draw a line",
               "R5.4 a line is one undo transaction, with its own label",
               rig.lastLabel + " (" + juce::String (rig.editsStarted) + "/"
                   + juce::String (rig.editsEnded) + ")");
    }

    {
        Rig rig;
        rig.ed.setTool (ScoreEditor::Line);

        const juce::Point<float> p0 (100.0f, 100.0f);
        down (rig, p0);
        up (rig, { 101.0f, 100.0f }, p0);   // a pixel: shorter than the page's time step

        check (rig.page.arcs.empty(),
               "R5.4 a line that is too short makes no arc",
               juce::String (rig.page.arcs.size()));

        check (rig.lastNotice == "The line is too short to draw - drag a little farther",
               "R5.4 the short line says so",
               rig.lastNotice);
    }

    // --- D1: the polyline and the Shift angle constraint -----------------------
    {
        // the constraint itself: nearest 45-degree step, same distance
        const juce::Point<float> a (100.0f, 100.0f);
        const auto h = upic::score_tools::constrainAngle45 (a, { 200.0f, 130.0f });
        check (std::abs (h.y - a.y) < 1.0e-3f && std::abs (h.x - (a.x + std::sqrt (100.0f * 100.0f + 30.0f * 30.0f))) < 1.0e-2f,
               "D1 Shift snaps a near-horizontal segment to 0 degrees",
               juce::String (h.x, 2) + ", " + juce::String (h.y, 2));
        const auto d = upic::score_tools::constrainAngle45 (a, { 200.0f, 190.0f });
        check (std::abs ((d.x - a.x) - (d.y - a.y)) < 1.0e-2f && d.x > a.x,
               "D1 Shift snaps a near-diagonal segment to 45 degrees",
               juce::String (d.x, 2) + ", " + juce::String (d.y, 2));
        const auto v = upic::score_tools::constrainAngle45 (a, { 95.0f, 250.0f });
        check (std::abs (v.x - a.x) < 1.0e-3f && v.y > a.y + 100.0f,
               "D1 Shift snaps a near-vertical segment to 90 degrees",
               juce::String (v.x, 2) + ", " + juce::String (v.y, 2));
    }

    {
        // three clicks (placed out of time order), finished with Enter
        Rig rig;
        rig.ed.setSnap (false);
        rig.ed.setTool (ScoreEditor::Polyline);

        const juce::Point<float> p0 (100.0f, 100.0f);
        const juce::Point<float> p1 (200.0f, 150.0f);
        const juce::Point<float> p2 (300.0f, 120.0f);

        click (rig, p2);
        check (rig.page.arcs.empty() && rig.editsStarted == 1
               && rig.editsEnded == 0 && rig.lastLabel == "Draw a polyline",
               "D1 the polyline opens one transaction on its first vertex",
               rig.lastLabel + " (" + juce::String (rig.editsStarted) + "/"
                   + juce::String (rig.editsEnded) + ")");
        click (rig, p0);
        click (rig, p1);
        check (rig.page.arcs.empty() && rig.editsEnded == 0,
               "D1 the polyline stays temporary until it is finished",
               juce::String (rig.page.arcs.size()));

        check (key (rig, juce::KeyPress::returnKey),
               "D1 Enter is consumed by the polyline in progress");
        check (rig.page.arcs.size() == 1,
               "D1 Enter finishes the polyline",
               juce::String (rig.page.arcs.size()));
        if (rig.page.arcs.size() == 1)
        {
            const auto& pts = rig.page.arcs.front().points;
            check (pts.size() == 3,
                   "D1 the polyline keeps its three vertices",
                   juce::String (pts.size()));
            check (pts.size() == 3
                   && pts[0].t < pts[1].t && pts[1].t < pts[2].t
                   && std::abs (pts[0].t - rig.ed.xToTime (p0.x)) < 0.02
                   && std::abs (pts[1].t - rig.ed.xToTime (p1.x)) < 0.02
                   && std::abs (pts[2].t - rig.ed.xToTime (p2.x)) < 0.02,
                   "D1 the polyline commits its points in time order",
                   pts.size() == 3 ? juce::String (pts[0].t, 3) + " .. " + juce::String (pts[2].t, 3)
                                   : juce::String ("wrong point count"));
        }
        check (rig.editsStarted == 1 && rig.editsEnded == 1
               && rig.lastLabel == "Draw a polyline",
               "D1 the polyline is one undo transaction, with its own label",
               rig.lastLabel + " (" + juce::String (rig.editsStarted) + "/"
                   + juce::String (rig.editsEnded) + ")");
    }

    {
        // Backspace removes the last vertex
        Rig rig;
        rig.ed.setSnap (false);
        rig.ed.setTool (ScoreEditor::Polyline);
        const juce::Point<float> p0 (100.0f, 100.0f);
        const juce::Point<float> p1 (200.0f, 150.0f);
        const juce::Point<float> p2 (300.0f, 120.0f);

        click (rig, p0);
        click (rig, p1);
        click (rig, p2);
        check (key (rig, juce::KeyPress::backspaceKey),
               "D1 Backspace is consumed by the polyline in progress");
        key (rig, juce::KeyPress::returnKey);
        check (rig.page.arcs.size() == 1 && rig.page.arcs.front().points.size() == 2,
               "D1 Backspace removes the last vertex",
               juce::String (rig.page.arcs.size()) + " arcs, "
                   + (rig.page.arcs.empty() ? juce::String ("-")
                                            : juce::String ((int) rig.page.arcs.front().points.size()) + " points"));
        if (rig.page.arcs.size() == 1)
        {
            const auto& pts = rig.page.arcs.front().points;
            check (pts.size() == 2
                   && std::abs (pts.back().t - rig.ed.xToTime (p1.x)) < 0.02,
                   "D1 the removed vertex is not committed",
                   pts.empty() ? juce::String ("no points") : juce::String (pts.back().t, 3));
        }
    }

    {
        // Backspace on the only vertex cancels the gesture
        Rig rig;
        rig.ed.setSnap (false);
        rig.ed.setTool (ScoreEditor::Polyline);
        const juce::Point<float> p0 (100.0f, 100.0f);
        click (rig, p0);
        key (rig, juce::KeyPress::backspaceKey);
        check (rig.page.arcs.empty() && rig.editsEnded == 0
               && ! key (rig, juce::KeyPress::escapeKey),
               "D1 Backspace on the only vertex cancels the polyline",
               juce::String (rig.page.arcs.size()));
        click (rig, p0);
        check (rig.editsStarted == 2,
               "D1 a polyline after a cancelled one opens a new transaction",
               juce::String (rig.editsStarted));
    }

    {
        // a single vertex cannot be finished
        Rig rig;
        rig.ed.setTool (ScoreEditor::Polyline);
        click (rig, { 100.0f, 100.0f });
        key (rig, juce::KeyPress::returnKey);
        check (rig.page.arcs.empty() && rig.editsEnded == 0
               && rig.lastNotice == "The polyline needs at least two points",
               "D1 a one-vertex polyline does not commit",
               rig.lastNotice);
    }

    {
        // a double-click finishes without duplicating the last vertex
        Rig rig;
        rig.ed.setSnap (false);
        rig.ed.setTool (ScoreEditor::Polyline);
        const juce::Point<float> p0 (100.0f, 100.0f);
        const juce::Point<float> p1 (200.0f, 150.0f);
        const juce::Point<float> p2 (300.0f, 120.0f);

        click (rig, p0);
        click (rig, p1);
        click (rig, p2);
        click (rig, p2, juce::ModifierKeys(), 2);
        check (rig.page.arcs.size() == 1
               && rig.page.arcs.front().points.size() == 3
               && rig.editsEnded == 1,
               "D1 a double-click finishes the polyline without duplicating its last vertex",
               juce::String (rig.page.arcs.size()) + " arcs, "
                   + (rig.page.arcs.empty() ? juce::String ("-")
                                            : juce::String ((int) rig.page.arcs.front().points.size()) + " points"));
    }

    {
        // Esc cancels the polyline
        Rig rig;
        rig.ed.setTool (ScoreEditor::Polyline);
        click (rig, { 100.0f, 100.0f });
        click (rig, { 200.0f, 150.0f });
        check (key (rig, juce::KeyPress::escapeKey),
               "D1 Esc is consumed by the polyline in progress");
        check (rig.page.arcs.empty() && rig.editsEnded == 0
               && ! key (rig, juce::KeyPress::returnKey),
               "D1 Esc cancels the polyline and leaves no arc",
               juce::String (rig.page.arcs.size()));
    }

    {
        // Shift snaps a line drag to 0 degrees
        const juce::ModifierKeys shift (juce::ModifierKeys::shiftModifier);
        Rig rig;
        rig.ed.setSnap (false);
        rig.ed.setTool (ScoreEditor::Line);
        const juce::Point<float> p0 (100.0f, 100.0f);
        const juce::Point<float> p1 (300.0f, 130.0f);
        down (rig, p0);
        drag (rig, p1, p0, shift);
        up (rig, p1, p0, shift);
        const auto end = upic::score_tools::constrainAngle45 (p0, p1);
        check (rig.page.arcs.size() == 1,
               "D1 a Shift line drag makes one arc",
               juce::String (rig.page.arcs.size()));
        if (rig.page.arcs.size() == 1)
        {
            const auto& pts = rig.page.arcs.front().points;
            check (pts.size() >= 2
                   && std::abs (pts.back().t - rig.ed.xToTime (end.x)) < 0.02
                   && std::abs (pts.back().freq - rig.ed.yToFreq (end.y)) < 1.0e-6
                   && std::abs (pts.back().freq - pts.front().freq) < 1.0e-6,
                   "D1 Shift snaps a line drag to 0 degrees (horizontal)",
                   pts.empty() ? juce::String ("no points") : juce::String (pts.back().t, 3));
        }
    }

    {
        // Shift snaps a line drag to 45 degrees
        const juce::ModifierKeys shift (juce::ModifierKeys::shiftModifier);
        Rig rig;
        rig.ed.setSnap (false);
        rig.ed.setTool (ScoreEditor::Line);
        const juce::Point<float> p0 (100.0f, 100.0f);
        const juce::Point<float> p1 (200.0f, 190.0f);
        down (rig, p0);
        drag (rig, p1, p0, shift);
        up (rig, p1, p0, shift);
        const auto end = upic::score_tools::constrainAngle45 (p0, p1);
        check (rig.page.arcs.size() == 1,
               "D1 a Shift line drag to 45 degrees makes one arc",
               juce::String (rig.page.arcs.size()));
        if (rig.page.arcs.size() == 1)
        {
            const auto& pts = rig.page.arcs.front().points;
            check (pts.size() >= 2
                   && std::abs ((end.x - p0.x) - (end.y - p0.y)) < 1.0e-2f
                   && std::abs (pts.back().t - rig.ed.xToTime (end.x)) < 0.02
                   && std::abs (pts.back().freq - rig.ed.yToFreq (end.y)) < 1.0e-3,
                   "D1 Shift snaps a line drag to 45 degrees",
                   pts.empty() ? juce::String ("no points") : juce::String (pts.back().t, 3));
        }
    }

    {
        // a near-vertical drag snaps to 90 degrees - a vertical line has no
        // duration, so the line tool refuses it
        const juce::ModifierKeys shift (juce::ModifierKeys::shiftModifier);
        Rig rig;
        rig.ed.setSnap (false);
        rig.ed.setTool (ScoreEditor::Line);
        const juce::Point<float> p0 (100.0f, 100.0f);
        down (rig, p0);
        drag (rig, { 90.0f, 300.0f }, p0, shift);
        up (rig, { 90.0f, 300.0f }, p0, shift);
        check (rig.page.arcs.empty()
               && rig.lastNotice == "The line is too short to draw - drag a little farther",
               "D1 Shift snaps a near-vertical line to 90 degrees (a vertical line has no duration)",
               rig.lastNotice);
    }

    {
        // Shift snaps each polyline segment from the previous vertex
        const juce::ModifierKeys shift (juce::ModifierKeys::shiftModifier);
        Rig rig;
        rig.ed.setSnap (false);
        rig.ed.setTool (ScoreEditor::Polyline);
        const juce::Point<float> p0 (100.0f, 100.0f);
        const juce::Point<float> p1 (200.0f, 130.0f);
        const juce::Point<float> p2 (300.0f, 250.0f);

        const auto v1 = upic::score_tools::constrainAngle45 (p0, p1);
        const auto v2 = upic::score_tools::constrainAngle45 (v1, p2);

        click (rig, p0);
        click (rig, p1, shift);
        click (rig, p2, shift);
        key (rig, juce::KeyPress::returnKey);

        check (rig.page.arcs.size() == 1,
               "D1 a Shift polyline makes one arc",
               juce::String (rig.page.arcs.size()));
        if (rig.page.arcs.size() == 1)
        {
            const auto& pts = rig.page.arcs.front().points;
            check (pts.size() == 3
                   && std::abs (pts[1].t - rig.ed.xToTime (v1.x)) < 0.02
                   && std::abs (pts[1].freq - rig.ed.yToFreq (v1.y)) < 1.0e-3
                   && std::abs (pts[2].t - rig.ed.xToTime (v2.x)) < 0.02
                   && std::abs (pts[2].freq - rig.ed.yToFreq (v2.y)) < 1.0e-3,
                   "D1 Shift snaps each polyline segment to 0/45/90 degrees",
                   pts.size() == 3 ? juce::String (pts[1].t, 3) + ", " + juce::String (pts[2].t, 3)
                                   : juce::String ("wrong point count"));
        }
    }

    {
        // the arc limit refuses a polyline before mutating the page
        Rig rig;
        for (int i = 1; i <= upic::limits::kMaxArcsPerPage; ++i)
            rig.addPointArc (i, 1.0, 440.0);
        const int nextBefore = rig.page.nextArcId;
        rig.ed.setSnap (false);
        rig.ed.setTool (ScoreEditor::Polyline);
        click (rig, { 100.0f, 100.0f });
        click (rig, { 200.0f, 150.0f });
        key (rig, juce::KeyPress::returnKey);
        check ((int) rig.page.arcs.size() == upic::limits::kMaxArcsPerPage
               && rig.page.nextArcId == nextBefore,
               "D1 a polyline at the arc limit is refused before mutating the page",
               juce::String ((int) rig.page.arcs.size()) + " arcs");
        check (rig.lastNotice == "This page already holds "
                   + juce::String (upic::limits::kMaxArcsPerPage)
                   + " arcs (the limit) - delete one before drawing another",
               "D1 the refused polyline says why", rig.lastNotice);
    }

    // --- the erase ---------------------------------------------------------------
    {
        Rig rig;
        rig.addPointArc (1, 2.0, 1000.0);

        rig.ed.setTool (ScoreEditor::Erase);
        const auto p = juce::Point<float> (rig.ed.timeToX (2.0), rig.ed.freqToY (1000.0));
        down (rig, p);
        up (rig, p, p);

        check (rig.page.arcs.empty(),
               "R5.4 the erase tool deletes the arc under the cursor",
               juce::String (rig.page.arcs.size()));

        check (rig.editsStarted == 1 && rig.lastLabel == "Delete",
               "R5.4 the erase is one undo transaction, labelled",
               rig.lastLabel);
    }

    {
        Rig rig;
        rig.ed.setTool (ScoreEditor::Erase);
        const auto p = juce::Point<float> (rig.ed.timeToX (6.0), rig.ed.freqToY (200.0));
        down (rig, p);
        up (rig, p, p);

        check (rig.page.arcs.empty() && rig.editsStarted == 0,
               "R5.4 the erase tool on empty space deletes nothing",
               juce::String (rig.editsStarted));
    }

    // --- the selection -------------------------------------------------------------
    {
        Rig rig;
        rig.addPointArc (1, 2.0, 1000.0);
        rig.addPointArc (2, 4.0, 800.0);

        rig.ed.setTool (ScoreEditor::Select);
        const auto p1 = juce::Point<float> (rig.ed.timeToX (2.0), rig.ed.freqToY (1000.0));
        const auto p2 = juce::Point<float> (rig.ed.timeToX (4.0), rig.ed.freqToY (800.0));

        down (rig, p1);
        up (rig, p1, p1);
        check (rig.ed.getSelectedArc() == 1,
               "R5.4 a click with the Select tool selects the arc under the cursor",
               juce::String (rig.ed.getSelectedArc()));

        down (rig, p1, juce::ModifierKeys::ctrlModifier);
        up (rig, p1, p1, juce::ModifierKeys::ctrlModifier);
        check (rig.ed.getSelectedArcs().empty(),
               "R5.4 a ctrl-click unselects the arc",
               juce::String (rig.ed.getSelectedArcs().size()));

        down (rig, p1);
        up (rig, p1, p1);
        down (rig, p2, juce::ModifierKeys::shiftModifier);
        up (rig, p2, p2, juce::ModifierKeys::shiftModifier);
        check (rig.ed.getSelectedArcs().size() == 2,
               "R5.4 a shift-click adds another arc to the selection",
               juce::String (rig.ed.getSelectedArcs().size()));

        down (rig, juce::Point<float> (600.0f, 330.0f));
        up (rig, juce::Point<float> (600.0f, 330.0f), juce::Point<float> (600.0f, 330.0f));
        check (rig.ed.getSelectedArcs().empty(),
               "R5.4 a click on empty space clears the selection",
               juce::String (rig.ed.getSelectedArcs().size()));
    }

    // --- the marquee ----------------------------------------------------------------
    {
        Rig rig;
        rig.addPointArc (1, 2.0, 1000.0);
        rig.addPointArc (2, 4.0, 800.0);

        rig.ed.setTool (ScoreEditor::Select);
        const juce::Point<float> from (100.0f, 100.0f);
        const juce::Point<float> to (500.0f, 300.0f);
        down (rig, from);
        drag (rig, to, from);
        up (rig, to, from);

        check (rig.ed.getSelectedArcs().size() == 2,
               "R5.4 the marquee takes the arcs inside it",
               juce::String (rig.ed.getSelectedArcs().size()));
    }

    // --- the move ----------------------------------------------------------------------
    {
        Rig rig;
        rig.addPointArc (1, 2.0, 1000.0);

        rig.ed.setTool (ScoreEditor::Select);
        const auto p = juce::Point<float> (rig.ed.timeToX (2.0), rig.ed.freqToY (1000.0));
        down (rig, p);
        up (rig, p, p);

        down (rig, p);
        drag (rig, { p.x + 100.0f, p.y }, p);
        up (rig, { p.x + 100.0f, p.y }, p);

        const double movedT = rig.page.arcs.empty() ? -1.0 : rig.page.arcs.front().points.front().t;
        const double expected = rig.ed.xToTime (p.x + 100.0f);
        check (std::abs (movedT - expected) < 0.02,
               "R5.4 a selected arc follows the pointer",
               juce::String (movedT, 3) + " vs " + juce::String (expected, 3));

        check (rig.lastLabel == "Move the arc",
               "R5.4 the move is one undo transaction, labelled",
               rig.lastLabel);
    }

    // --- the zone --------------------------------------------------------------------------
    {
        Rig rig;
        rig.ed.setTool (ScoreEditor::Zone);

        const juce::Point<float> from (200.0f, 150.0f);
        const juce::Point<float> to (400.0f, 250.0f);
        down (rig, from);
        drag (rig, to, from);
        up (rig, to, from);

        check (rig.page.zones.size() == 1,
               "R5.4 a drag with the Zone tool draws a zone",
               juce::String (rig.page.zones.size()));

        if (rig.page.zones.size() == 1)
        {
            const auto& z = rig.page.zones.front();
            const double t0 = rig.ed.xToTime (from.x);
            const double t1 = rig.ed.xToTime (to.x);
            check (std::abs (z.t0 - t0) < 0.02 && std::abs (z.t1 - t1) < 0.02,
                   "R5.4 the zone's times follow the drag",
                   juce::String (z.t0, 3) + " .. " + juce::String (z.t1, 3));
            const double f0 = juce::jmin (rig.ed.yToFreq (from.y), rig.ed.yToFreq (to.y));
            const double f1 = juce::jmax (rig.ed.yToFreq (from.y), rig.ed.yToFreq (to.y));
            check (std::abs (z.f0 - f0) < 1.0 && std::abs (z.f1 - f1) < 1.0,
                   "R5.4 the zone's pitches follow the drag",
                   juce::String (z.f0, 1) + " .. " + juce::String (z.f1, 1));
        }

        check (rig.lastLabel == "Add a sieve zone",
               "R5.4 the zone is one undo transaction, labelled",
               rig.lastLabel);
    }

    {
        Rig rig;
        rig.addPointArc (1, 2.0, 1000.0);

        rig.ed.setTool (ScoreEditor::Zone);
        const auto p = juce::Point<float> (rig.ed.timeToX (2.0), rig.ed.freqToY (1000.0));
        down (rig, p);
        up (rig, p, p);

        check (rig.ed.getSelectedZone() == -1,
               "R5.4 the Zone tool on an arc takes no zone",
               juce::String (rig.ed.getSelectedZone()));
    }

    // D9 selection transforms preview the full curve and commit once.
    {
        Rig rig;
        rig.addPointArc (1, 2.0, 220.0);
        auto& points = rig.page.arcs.front().points;
        points.push_back ({ 4.0, 880.0, 0.4f });
        rig.page.pitchLo = 110.0;
        rig.page.pitchHi = 3520.0;
        rig.ed.setTool (ScoreEditor::Select);
        rig.ed.setSelectedArc (1);
        const auto at = [&] (double timeSec, double pitch)
        {
            return juce::Point<float> { rig.ed.timeToX (timeSec), rig.ed.freqToY (pitch) };
        };
        const auto handle = at (4.0, 880.0);
        juce::Image image (juce::Image::RGB, 800, 400, true, juce::SoftwareImageType());
        {
            juce::Graphics graphics (image);
            rig.ed.paint (graphics);
        }
        check (image.getPixelAt ((int) handle.x, (int) handle.y)
                    == juce::Colour (upic::score_gesture_theme::look().marqueeBorder)
                  && rig.editsStarted == 0,
               "D9 the corner handle renders without opening a transaction");
        const auto to = at (5.0, 1760.0);
        down (rig, handle);
        drag (rig, to, handle);
        check (upic::exactlyEqual (points[1].t, 4.0) && upic::exactlyEqual (points[1].freq, 880.0) && rig.editsStarted == 0,
               "D9 a handle preview leaves the document alone");
        up (rig, to, handle);
        check (upic::exactlyEqual (points[0].t, 2.0) && upic::exactlyEqual (points[0].freq, 220.0)
                  && std::abs (points[1].t - 5.0) < 1e-6 && std::abs (points[1].freq - 1760.0) < 0.01
                  && upic::exactlyEqual (points[1].i, 0.4f) && rig.editsStarted == 1 && rig.editsEnded == 1
                  && rig.lastLabel == "Scale selected arcs",
               "D9 scaling keeps the opposite corner fixed and uses logarithmic pitch");

        const auto newHandle = at (points[1].t, points[1].freq);
        const auto wider = at (6.0, points[1].freq);
        const juce::ModifierKeys shift (juce::ModifierKeys::shiftModifier);
        down (rig, newHandle, shift);
        drag (rig, wider, newHandle, shift);
        up (rig, wider, newHandle, shift);
        const double timeScale = (points[1].t - 2.0) / 3.0;
        const double pitchScale = std::log2 (points[1].freq / 220.0) / 3.0;
        check (std::abs (timeScale - pitchScale) < 1e-6 && timeScale > 1.2 && rig.editsStarted == 2,
               "D9 Shift scales time and log pitch by the same factor");

        const auto corner = at (points[1].t, points[1].freq);
        down (rig, corner);
        drag (rig, corner.translated (600.0f, -300.0f), corner);
        key (rig, juce::KeyPress::escapeKey);
        up (rig, corner, corner);
        check (rig.editsStarted == 2 && at (points[1].t, points[1].freq) == corner,
               "D9 Escape discards the handle preview without an undo step");
        down (rig, corner);
        up (rig, corner, corner);
        check (rig.editsStarted == 2, "D9 clicking a handle without moving is a no-op");
        down (rig, corner);
        const auto outside = corner.translated (600.0f, -300.0f);
        drag (rig, outside, corner);
        up (rig, outside, corner);
        check (std::abs (points[1].t - 8.0) < 1e-6 && std::abs (points[1].freq - 3520.0) < 0.01
                  && points[0].t <= points[1].t,
               "D9 scaling stops at both page limits and preserves time order");

        const auto interior = at (5.0, 260.0);
        const auto left = at (4.0, 260.0);
        down (rig, interior);
        drag (rig, left, interior);
        up (rig, left, interior);
        check (std::abs (points[0].t - 1.0) < 1e-6 && std::abs (points[1].t - 7.0) < 1e-6
                  && upic::exactlyEqual (points[0].freq, 220.0) && rig.lastLabel == "Move the arc",
               "D9 dragging inside the box away from the arc translates the whole selection");
    }

    {
        Rig rig;
        rig.addPointArc (1, 1.12, 440.0);
        rig.addPointArc (2, 4.13, 440.0);
        rig.addPointArc (3, 5.87, 440.0);
        rig.page.nextArcId = 4;
        rig.ed.setTool (ScoreEditor::Select);
        rig.ed.setSelectedArcs ({ 1, 2, 3 });
        rig.ed.setTimeGrid (4.0);
        const juce::ModifierKeys shortcut (juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier);
        const auto press = [&] (int code) { return rig.ed.keyPressed (juce::KeyPress (code, shortcut, 0)); };
        const auto time = [&] (size_t i) { return rig.page.arcs[i].startTime(); };
        check (press ('Q') && upic::exactlyEqual (time (0), 1.0) && upic::exactlyEqual (time (1), 4.25) && upic::exactlyEqual (time (2), 5.75)
                  && rig.editsStarted == 1 && rig.editsEnded == 1,
               "D9 the quantise shortcut commits all selected arcs in one transaction");
        press ('E');
        check (upic::exactlyEqual (time (1), 3.375) && rig.editsStarted == 2, "D9 the distribute shortcut commits the middle start");
        rig.playhead = 2.5;
        press ('L');
        check (upic::exactlyEqual (time (0), 2.5) && upic::exactlyEqual (time (1), 2.5) && upic::exactlyEqual (time (2), 2.5) && rig.editsStarted == 3,
               "D9 the playhead shortcut aligns all starts in one transaction");
        press ('G');
        check (rig.editsStarted == 3, "D9 re-aligning arcs already on the grid opens no transaction");

        SelfTestAccess::arrayArcs (rig.ed, 1, 1.0, 12.0);
        SelfTestAccess::arrayArcs (rig.ed, upic::limits::kMaxArcsPerPage, 1.0, 12.0);
        check (rig.page.arcs.size() == 3 && rig.page.nextArcId == 4 && rig.editsStarted == 3
                  && rig.lastNotice.isNotEmpty(),
               "D9 the array default is a no-op and overflow leaves all arcs and IDs untouched");
        SelfTestAccess::arrayArcs (rig.ed, 3, 1.0, 12.0);
        check (rig.page.arcs.size() == 9 && rig.page.nextArcId == 10 && rig.editsStarted == 4 && rig.editsEnded == 4
                  && rig.ed.getSelectedArcs().size() == 6,
               "D9 the array adds all repeats with fresh IDs in one transaction");
        check (rig.page.arcs[3].id == 4 && rig.page.arcs[6].id == 7
                  && upic::exactlyEqual (time (3), 3.5) && upic::exactlyEqual (time (6), 4.5)
                  && std::abs (rig.page.arcs[6].points[0].freq - 1760.0) < 0.01,
               "D9 successive repeats accumulate interval and semitone steps");
    }

    // Points uses its own selection and keeps the model untouched until release.
    {
        Rig rig;
        rig.addPointArc (1, 1.0, 440.0);
        auto& points = rig.page.arcs.front().points;
        points = { { 1.0, 440.0, 0.2f }, { 3.0, 440.0, 0.4f }, { 5.0, 440.0, 0.8f } };
        rig.ed.setTool (ScoreEditor::Points);
        const auto middle = juce::Point<float> { rig.ed.timeToX (3.0), rig.ed.freqToY (440.0) };
        click (rig, middle);
        juce::Image image (juce::Image::RGB, 800, 400, true, juce::SoftwareImageType());
        {
            juce::Graphics graphics (image);
            rig.ed.paint (graphics);
        }
        const auto accent = juce::Colour (upic::score_gesture_theme::look().marqueeBorder);
        const auto centre = image.getPixelAt ((int) middle.x, (int) middle.y);
        check (centre == accent, "D8 the selected point is drawn in the gesture accent",
               centre.toDisplayString (true) + " vs " + accent.toDisplayString (true));
        check (rig.ed.getSelectedArcs().empty() && rig.editsStarted == 0,
               "D8 picking a point leaves arc selection and the transaction alone");

        const auto beyond = juce::Point<float> { rig.ed.timeToX (6.0), middle.y - 20.0f };
        down (rig, middle);
        drag (rig, beyond, middle);
        check (upic::exactlyEqual (points[1].t, 3.0) && upic::exactlyEqual (points[1].freq, 440.0) && rig.editsStarted == 0,
               "D8 a point drag is a view-only preview before release");
        up (rig, beyond, middle);
        check (upic::exactlyEqual (points[0].t, 1.0) && upic::exactlyEqual (points[2].t, 5.0)
                   && points[1].t > 4.999 && points[1].t < points[2].t
                   && upic::exactlyEqual (points[0].freq, 440.0) && points[1].freq > 440.0 && upic::exactlyEqual (points[2].freq, 440.0),
               "D8 only the selected point moves and its time stops before the next point");
        check (rig.editsStarted == 1 && rig.editsEnded == 1 && rig.lastLabel == "Move points",
               "D8 a drag is one named transaction");

        const auto now = juce::Point<float> { rig.ed.timeToX (points[1].t), rig.ed.freqToY (points[1].freq) };
        down (rig, now);
        drag (rig, now.translated (-20.0f, 0.0f), now);
        drag (rig, now, now);
        up (rig, now, now);
        check (rig.editsStarted == 1, "D8 returning the drag to its origin opens no transaction");

        const juce::ModifierKeys alt (juce::ModifierKeys::altModifier);
        const auto t0 = points[1].t;
        const auto f0 = points[1].freq;
        down (rig, now, alt);
        drag (rig, now.translated (22.0f, -250.0f), now, alt);
        up (rig, now.translated (22.0f, -250.0f), now, alt);
        check (upic::exactlyEqual (points[1].i, 1.0f) && upic::exactlyEqual (points[0].i, 0.2f) && upic::exactlyEqual (points[2].i, 0.8f)
                  && upic::exactlyEqual (points[1].t, t0) && upic::exactlyEqual (points[1].freq, f0) && rig.lastLabel == "Edit intensity",
               "D8 Alt-drag clamps intensity at one and leaves geometry untouched");
        down (rig, now, alt);
        drag (rig, now.translated (0.0f, 250.0f), now, alt);
        up (rig, now.translated (0.0f, 250.0f), now, alt);
        check (upic::exactlyEqual (points[1].i, 0.0f), "D8 Alt-drag clamps intensity at zero");
        down (rig, now, alt);
        drag (rig, now.translated (0.0f, -250.0f), now, alt);
        key (rig, juce::KeyPress::escapeKey);
        up (rig, now, now, alt);
        check (upic::exactlyEqual (points[1].i, 0.0f) && rig.editsStarted == 3,
               "D8 Escape drops the intensity preview without an undo step");
    }

    {
        Rig rig;
        rig.addPointArc (1, 1.0, 440.0);
        auto& points = rig.page.arcs.front().points;
        points = { { 1.0, 440.0, 0.2f }, { 5.0, 1760.0, 0.8f } };
        rig.ed.setTool (ScoreEditor::Points);
        const juce::Point<float> midpoint { rig.ed.timeToX (3.0), rig.ed.freqToY (880.0) };
        click (rig, midpoint, {}, 2);
        check (points.size() == 3 && std::abs (points[1].t - 3.0) < 1e-5
                  && std::abs (points[1].freq - 880.0) < 0.01 && std::abs (points[1].i - 0.5f) < 1e-5f
                  && rig.lastLabel == "Add a point",
               "D8 double-click inserts at the pointer time with log pitch and intensity interpolation");
        rig.ed.setTimeGrid (4.0);
        const juce::ModifierKeys shift (juce::ModifierKeys::shiftModifier);
        rig.ed.keyPressed (juce::KeyPress (juce::KeyPress::rightKey, shift, 0));
        rig.ed.keyPressed (juce::KeyPress (juce::KeyPress::upKey, shift, 0));
        check (points.size() == 3 && std::abs (points[1].t - 3.25) < 1e-5
                  && std::abs (points[1].freq - 1760.0) < 0.01 && rig.editsStarted == 3,
               "D8 Shift-arrows nudge the new selection by a time-grid division and an octave");
        key (rig, juce::KeyPress::deleteKey);
        check (points.size() == 2 && upic::exactlyEqual (points[0].t, 1.0) && upic::exactlyEqual (points[1].t, 5.0)
                  && rig.lastLabel == "Delete points",
               "D8 Delete removes the selected point only");

        const juce::Point<float> from { rig.ed.timeToX (0.5), rig.ed.freqToY (2200.0) };
        const juce::Point<float> to { rig.ed.timeToX (5.5), rig.ed.freqToY (300.0) };
        down (rig, to);
        drag (rig, from, to);
        up (rig, from, to);
        check (rig.editsStarted == 4, "D8 the point marquee opens no transaction");
        key (rig, juce::KeyPress::deleteKey);
        check (points.size() == 1 && upic::exactlyEqual (points.front().t, 1.0) && rig.editsStarted == 5,
               "D8 deleting a whole marquee preserves the first point and the arc");
        click (rig, { rig.ed.timeToX (1.0), rig.ed.freqToY (440.0) });
        key (rig, juce::KeyPress::deleteKey);
        check (points.size() == 1 && rig.editsStarted == 5, "D8 deleting a lone point is a no-op");
    }

    {
        Rig rig;
        rig.addPointArc (1, 1.0, 440.0);
        rig.addPointArc (2, 3.0, 440.0);
        rig.addPointArc (3, 5.0, 440.0);
        rig.page.arcs[2].mode = 1;
        rig.ed.setTool (ScoreEditor::Points);
        const auto pt = [&] (double timeSec) { return juce::Point<float> (rig.ed.timeToX (timeSec), rig.ed.freqToY (440.0)); };
        click (rig, pt (1.0));
        click (rig, pt (3.0), juce::ModifierKeys (juce::ModifierKeys::shiftModifier));
        click (rig, pt (1.0), juce::ModifierKeys (juce::ModifierKeys::ctrlModifier));
        click (rig, pt (5.0), juce::ModifierKeys (juce::ModifierKeys::shiftModifier));
        key (rig, juce::KeyPress::rightKey);
        check (upic::exactlyEqual (rig.page.arcs[0].points[0].t, 1.0)
                  && std::abs (rig.page.arcs[1].points[0].t - 3.02) < 1e-6
                  && upic::exactlyEqual (rig.page.arcs[2].points[0].t, 5.0),
               "D8 Shift adds, Ctrl toggles, and the point hit test ignores other layers");
        rig.ed.setLayer (1);
        rig.ed.setLayer (0);
        key (rig, juce::KeyPress::rightKey);
        check (rig.editsStarted == 1, "D8 switching layers clears point selection");
    }

    if (auto shell = std::make_unique<MainComponent> (true))
    {
        shell->setSize (1280, 800);
        auto& ed = SelfTestAccess::scoreEditor (*shell);
        ed.setTool (ScoreEditor::Points);
        const auto& page = HostTestAccess::page (*shell);
        std::optional<juce::Point<float>> pos;
        for (const auto& arc : page.arcs)
        {
            if (arc.mode != ed.getLayer()) continue;
            for (const auto& point : arc.points)
                if (point.t > 0.5 && point.t < page.durationSec - 0.5 && point.i > 0.0f)
                {
                    pos = { ed.timeToX (point.t), ed.freqToY (point.freq) };
                    if (ed.getLocalBounds().toFloat().reduced (16.0f).contains (*pos)) break;
                    pos.reset();
                }
            if (pos) break;
        }
        check (pos.has_value(), "D8 the standalone shell has a visible test point");
        if (pos)
        {
            const auto revision = SelfTestAccess::document (*shell).revision();
            const auto publications = shell->modelSnapshotPublishCount();
            const auto undoDepth = shell->undoDepth();
            ed.mouseDown (event (ed, *pos, {}, false, *pos));
            ed.mouseUp (event (ed, *pos, {}, false, *pos));
            check (SelfTestAccess::document (*shell).revision() == revision
                      && shell->modelSnapshotPublishCount() == publications && shell->undoDepth() == undoDepth,
                   "D8 point selection does not change revision, publication count or undo history");
            const juce::ModifierKeys alt (juce::ModifierKeys::altModifier);
            const auto target = pos->translated (0.0f, 200.0f);
            ed.mouseDown (event (ed, *pos, alt, false, *pos));
            ed.mouseDrag (event (ed, target, alt, true, *pos));
            ed.mouseUp (event (ed, target, alt, true, *pos));
            check (SelfTestAccess::document (*shell).revision() == revision + 1
                      && shell->modelSnapshotPublishCount() == publications + 1 && shell->undoDepth() == undoDepth + 1,
                   "D8 a point edit increments revision, publication count and undo depth once");
            shell->undo();
            check (shell->undoDepth() == undoDepth, "D8 the shell can undo the point gesture");
        }
    }

    // Visual and audio feedback stay outside the document transaction.
    {
        Rig rig;
        rig.ed.setTool (ScoreEditor::Line);
        const juce::Point<float> start { 140.0f, 90.0f }, end { 360.0f, 155.0f };
        std::vector<std::pair<double, float>> targets;
        rig.ed.onDrawingTone = [&] (double hz, float level) { targets.emplace_back (hz, level); };
        down (rig, start);
        key (rig, juce::KeyPress::escapeKey);
        up (rig, start, start);
        check (targets.empty(), "D11 the disabled audition sends no pointer target");

        rig.ed.setLiveAudition (true);
        down (rig, start);
        const auto edits = rig.editsStarted;
        rig.ed.mouseExit (event (rig.ed, start, {}, false, start));
        drag (rig, end, start);
        key (rig, juce::KeyPress::escapeKey);
        drag (rig, start, start);
        check (targets.size() == 4 && std::abs (targets[0].first - rig.ed.yToFreq (start.y)) < 1e-8
                   && upic::exactlyEqual (targets[1].first, 0.0) && std::abs (targets[2].first - rig.ed.yToFreq (end.y)) < 1e-8
                   && upic::exactlyEqual (targets[3].first, 0.0) && rig.editsStarted == edits && rig.editsEnded == 0
                   && rig.page.arcs.empty(),
               "D11 drawing follows pointer pitch and stops on leave and Escape without a document change");
        up (rig, start, start);

        rig.addPointArc (3, 2.0, 440.0);
        rig.page.arcs.front().points.front().i = 0.4f;
        rig.ed.setTool (ScoreEditor::Points);
        const juce::Point<float> point { rig.ed.timeToX (2.0), rig.ed.freqToY (440.0) };
        targets.clear();
        down (rig, point);
        const auto moved = point.translated (8.0f, -10.0f);
        drag (rig, moved, point);
        check (targets.size() == 1 && upic::exactlyEqual (targets.front().second, 0.4f)
                   && std::abs (targets.front().first - rig.ed.yToFreq (moved.y)) < 1e-8
                   && upic::exactlyEqual (rig.page.arcs.front().points.front().t, 2.0),
               "D11 Points auditions the dragged point intensity during the view-only preview");
        up (rig, moved, point);
        check (targets.size() == 2 && upic::exactlyEqual (targets.back().first, 0.0),
               "D11 pointer release stops a point audition");
    }

    {
        auto app = std::make_unique<MainComponent> (true);
        app->setSize (1280, 800);
        app->prepareToPlay (512, 48000.0);
        const auto undo = app->undoDepth();
        const auto publications = app->modelSnapshotPublishCount();
        const auto revision = SelfTestAccess::document (*app).revision();
        const auto defaults = app->sessionSettingsToVar();
        check (! (bool) defaults.getProperty ("intensityDisplay", true)
                   && ! (bool) defaults.getProperty ("liveAudition", true),
               "D11 both feedback toggles default to off");
        auto settings = app->sessionSettingsToVar();
        settings.getDynamicObject()->setProperty ("intensityDisplay", true);
        settings.getDynamicObject()->setProperty ("liveAudition", true);
        app->sessionSettingsFromVar (settings);
        const auto saved = app->sessionSettingsToVar();
        auto& ed = SelfTestAccess::scoreEditor (*app);
        check ((bool) saved.getProperty ("intensityDisplay", false) && (bool) saved.getProperty ("liveAudition", false),
               "D11 both feedback preferences round-trip");
        ed.setLiveAudition (true);
        ed.setTool (ScoreEditor::Line);
        const juce::Point<float> origin { 150.0f, 82.0f };
        ed.mouseDown (event (ed, origin, {}, false, origin));
        std::array<float, 512> output {};
        SelfTestAccess::mixDrawingTone (*app, output.data(), (int) output.size());
        check (std::all_of (output.begin(), output.end(), [] (float value) { return upic::exactlyEqual (value, 0.0f); })
                   && app->undoDepth() == undo && app->modelSnapshotPublishCount() == publications
                   && SelfTestAccess::document (*app).revision() == revision,
               "D11 a prepared plugin/headless shell refuses drawing audition without editing the model");
        ed.mouseUp (event (ed, origin, {}, false, origin));
        app->releaseResources();
    }

    {
        // Use the real shell transaction and codec to verify exact undo and
        // all the non-point fields, including material and routing.
        auto app = std::make_unique<MainComponent> (true);
        app->setSize (1280, 800);
        const auto fixture = juce::JSON::parse (
            R"({"pages":[{"duration":8,"nextArcId":6,"arcs":[)"
            R"({"id":4,"mode":0,"waveformId":1,"envelopeId":0,"intensity":0.45,"muted":true,)"
            R"("points":[{"t":1,"f":220,"i":0.3},{"t":2,"f":330,"i":0.9},{"t":3,"f":860,"i":0.5},)"
            R"({"t":4,"f":660,"i":0.4},{"t":5,"f":880,"i":0.7}]},)"
            R"({"id":5,"mode":0,"points":[{"t":6,"f":500}]}]}]})");
        const bool loaded = app->loadFromVar (fixture);
        check (loaded && HostTestAccess::page (*app).arcs.size() == 2, "D12 the shell fixture loads");
        if (loaded && HostTestAccess::page (*app).arcs.size() == 2)
        {
            auto& ed = SelfTestAccess::scoreEditor (*app);
            ed.setTool (ScoreEditor::Select);
            ed.setSelectedArc (5);
            const auto snapshots = app->modelSnapshotPublishCount();
            const auto undo = app->undoDepth();
            const auto revision = SelfTestAccess::document (*app).revision();
            SelfTestAccess::beautify (ed, 71);
            check (app->undoDepth() == undo && app->modelSnapshotPublishCount() == snapshots
                       && SelfTestAccess::document (*app).revision() == revision,
                   "D12 a one-point selection creates no transaction or publication");

            const auto before = HostTestAccess::page (*app).arcs.front();
            const auto beforeVar = juce::JSON::toString (upic::arcToVar (before));
            const auto otherArc = juce::JSON::toString (upic::arcToVar (HostTestAccess::page (*app).arcs.back()));
            const std::map<int, std::pair<int, int>> range { { 4, { 1, 3 } } };
            ed.setTool (ScoreEditor::Points);
            SelfTestAccess::beautify (ed, 71, &range);
            const auto& after = HostTestAccess::page (*app).arcs.front();
            auto metadataOnly = after;
            metadataOnly.points = before.points;
            check (! upic::exactlyEqual (after.points[2].freq, before.points[2].freq) && upic::exactlyEqual (after.points[1].t, 2.0)
                       && upic::exactlyEqual (after.points[3].t, 4.0) && upic::exactlyEqual (after.points[0].freq, before.points[0].freq)
                       && upic::exactlyEqual (after.points[4].freq, before.points[4].freq) && upic::exactlyEqual (after.points[2].i, before.points[2].i)
                       && juce::JSON::toString (upic::arcToVar (metadataOnly)) == beforeVar
                       && juce::JSON::toString (upic::arcToVar (HostTestAccess::page (*app).arcs.back())) == otherArc,
                   "D12 fitting a point range changes only its contour and keeps the arc's fields");
            check (app->undoDepth() == undo + 1 && app->modelSnapshotPublishCount() == snapshots + 1
                      && SelfTestAccess::document (*app).revision() == revision + 1,
                   "D12 a fit creates one undo step, one revision and one publication");
            app->undo();
            check (app->undoDepth() == undo && juce::JSON::toString (upic::arcToVar (HostTestAccess::page (*app).arcs.front())) == beforeVar,
                   "D12 undo restores the exact original arc and points");
        }
    }

    {
        Rig rig;
        rig.addPointArc (1, 1.0, 220.0);
        auto& points = rig.page.arcs.front().points;
        points.push_back ({ 2.0, 440.0 });
        points.push_back ({ 3.0, 880.0 });
        rig.page.arcs.resize ((size_t) upic::limits::kMaxArcsPerPage);
        rig.ed.setTool (ScoreEditor::Select);
        rig.ed.setSelectedArc (1);
        const int nextId = rig.page.nextArcId;
        SelfTestAccess::beautify (rig.ed, 78);
        check (rig.page.arcs.size() == (size_t) upic::limits::kMaxArcsPerPage
                   && rig.page.arcs.front().points.size() == 2 && rig.page.nextArcId == nextId
                   && rig.editsStarted == 1 && rig.editsEnded == 1 && rig.lastLabel == "Reduce points",
               "D12 reduction succeeds at the arc limit without adding arcs or taking IDs");
        SelfTestAccess::beautify (rig.ed, 78);
        check (rig.editsStarted == 1, "D12 repeating a no-op reduction adds no undo step");
    }

    {
        auto app = std::make_unique<MainComponent> (true);
        app->setSize (1280, 800);
        const auto fixture = juce::JSON::parse (
            R"({"pages":[{"duration":4,"arcs":[{"id":1,"points":[{"t":0,"f":100},{"t":2,"f":400}]},)"
            R"({"id":2,"points":[{"t":0,"f":220},{"t":2,"f":660}]},)"
            R"({"id":3,"mode":1,"points":[{"t":0,"f":110}]}]}]})");
        const bool loaded = app->loadFromVar (fixture);
        check (loaded && HostTestAccess::page (*app).arcs.size() == 3, "D13 the interpolation shell fixture loads");
        if (loaded && HostTestAccess::page (*app).arcs.size() == 3)
        {
            auto& canvas = SelfTestAccess::scoreEditor (*app);
            canvas.setTool (ScoreEditor::Select);
            canvas.setSelectedArcs ({ 1, 2 });
            const auto pub = app->modelSnapshotPublishCount();
            const auto depth = app->undoDepth();
            const auto revision = SelfTestAccess::document (*app).revision();
            const auto original = upic::Arc::geometryFingerprint (HostTestAccess::page (*app).arcs[0].points);
            SelfTestAccess::setSelectedInterpolation (canvas, upic::Arc::monotone);
            const auto& arcs = HostTestAccess::page (*app).arcs;
            check (arcs[0].interp == upic::Arc::monotone && arcs[1].interp == upic::Arc::monotone
                      && arcs[2].interp == upic::Arc::linear
                      && upic::Arc::geometryFingerprint (arcs[0].points) == original
                      && app->undoDepth() == depth + 1 && app->modelSnapshotPublishCount() == pub + 1
                      && SelfTestAccess::document (*app).revision() == revision + 1,
                   "D13 changing interpolation commits the selected arcs in one undo step and publication");
            auto& publisher = SelfTestAccess::snapshotPublisher (*app);
            const auto* snapshot = publisher.take();
            check (snapshot && snapshot->pages[(size_t) SelfTestAccess::currentPage (*app)].arcs[1].interp == upic::Arc::monotone,
                   "D13 the playback snapshot carries interpolation by value");
            publisher.retireReader();
            SelfTestAccess::setSelectedInterpolation (canvas, upic::Arc::monotone);
            check (app->undoDepth() == depth + 1 && app->modelSnapshotPublishCount() == pub + 1,
                   "D13 selecting the current mode opens no edit");
            app->undo();
            check (HostTestAccess::page (*app).arcs[0].interp == upic::Arc::linear
                       && HostTestAccess::page (*app).arcs[1].interp == upic::Arc::linear && app->undoDepth() == depth,
                   "D13 undo restores both selected arc modes");
        }
    }

    {
        auto app = std::make_unique<MainComponent> (true);
        app->setSize (1280, 800);
        const auto fixture = juce::JSON::parse (
            R"({"pages":[{"duration":4,"ambLo":80,"ambHi":1500,"nextArcId":6,"nextGroupId":13,)"
            R"("arcs":[{"id":5,"mode":0,"waveformId":1,"intensity":0.4,"interp":3,)"
            R"("points":[{"t":1,"f":100,"i":0.5},{"t":2,"f":600,"i":0.8}]}],)"
            R"("groups":[{"id":12,"name":"Original","arcs":[5]}]}]})");
        const bool loaded = app->loadFromVar (fixture);
        check (loaded && HostTestAccess::page (*app).arcs.size() == 1, "D14 the harmonic series fixture loads");
        if (loaded && HostTestAccess::page (*app).arcs.size() == 1)
        {
            auto& canvas = SelfTestAccess::scoreEditor (*app);
            canvas.setTool (ScoreEditor::Select);
            canvas.setSelectedArc (5);
            const auto prior = HostTestAccess::page (*app);
            const auto undo = app->undoDepth();
            const auto pubs = app->modelSnapshotPublishCount();
            const auto rev = SelfTestAccess::document (*app).revision();
            const bool added = SelfTestAccess::generateHarmonics (canvas, 3, true, "  Harmonic series  ");
            const auto& page = HostTestAccess::page (*app);
            check (added && page.arcs.size() == 4 && page.groups.size() == 2
                       && page.groups[0].arcIds == std::vector<int> { 5 }
                       && page.groups[1].id == 13 && page.groups[1].name == "Harmonic series"
                       && page.groups[1].arcIds == std::vector<int> { 6, 7, 8 }
                       && canvas.getSelectedArcs() == page.groups[1].arcIds
                       && page.nextArcId == 9 && page.nextGroupId == 14
                       && juce::JSON::toString (upic::arcToVar (page.arcs[0])) == juce::JSON::toString (upic::arcToVar (prior.arcs[0])),
                   "D14 the new group contains precisely the fresh copies and the source keeps its membership");
            check (added && app->undoDepth() == undo + 1 && app->modelSnapshotPublishCount() == pubs + 1
                       && SelfTestAccess::document (*app).revision() == rev + 1
                       && SelfTestAccess::flashMessage (*app).containsIgnoreCase ("clamped"),
                   "D14 generation commits once, publishes once, and reports clamped pitches");

            const auto encoded = juce::JSON::toString (upic::pageToVar (page));
            const auto round = upic::pageFromVar (juce::JSON::parse (encoded));
            check (round.groups.size() == 2 && round.arcs.size() == 4 && round.groups[1].name == "Harmonic series"
                       && round.groups[1].arcIds == std::vector<int> { 6, 7, 8 }
                       && upic::exactlyEqual (round.arcs[3].points[1].freq, 1500.0) && round.arcs[3].interp == upic::Arc::monotone,
                   "D14 harmonic copies and their group round-trip using the existing page format");
            app->undo();
            const auto& restored = HostTestAccess::page (*app);
            check (restored.arcs.size() == 1 && restored.groups.size() == 1
                       && restored.nextArcId == prior.nextArcId && restored.nextGroupId == prior.nextGroupId
                       && app->undoDepth() == undo,
                   "D14 a single undo removes the entire series and group and restores both counters");
        }
    }

    {
        Rig rig;
        rig.addPointArc (1, 1.0, 220.0);
        rig.ed.setSelectedArc (1);
        rig.page.arcs.resize ((size_t) upic::limits::kMaxArcsPerPage - 1);
        const bool arcRefused = ! SelfTestAccess::generateHarmonics (rig.ed, 3, false, "Test");
        check (arcRefused && rig.page.arcs.size() == (size_t) upic::limits::kMaxArcsPerPage - 1
                   && rig.page.groups.empty() && rig.editsStarted == 0
                   && rig.page.nextArcId == 1 && rig.page.nextGroupId == 1,
               "D14 arc overflow refuses atomically without consuming IDs");
        rig.page.arcs.resize (1);
        rig.page.groups.resize ((size_t) upic::limits::kMaxGroupsPerPage);
        const bool groupRefused = ! SelfTestAccess::generateHarmonics (rig.ed, 2, false, "Test");
        check (groupRefused && rig.page.arcs.size() == 1
                   && rig.page.groups.size() == (size_t) upic::limits::kMaxGroupsPerPage && rig.editsStarted == 0,
               "D14 a full group bank refuses before opening a transaction");
    }

    // --- the scrub ----------------------------------------------------------------------------
    {
        Rig rig;
        rig.ed.setTool (ScoreEditor::Draw);

        // the centre band: the scrub target, whatever the tool is
        const auto band = SelfTestAccess::timeStripHitRect (rig.ed);
        const juce::Point<float> p (300.0f, band.getCentreY());
        down (rig, p);
        up (rig, p, p);

        check (rig.page.arcs.empty(),
               "R5.4 the scrub band draws nothing",
               juce::String (rig.page.arcs.size()));

        check (std::abs (rig.playhead - rig.ed.xToTime (p.x)) < 0.02,
               "R5.4 the scrub band moves the playhead",
               juce::String (rig.playhead, 3) + " vs " + juce::String (rig.ed.xToTime (p.x), 3));
    }
}
