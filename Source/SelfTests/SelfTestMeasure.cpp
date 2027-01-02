#include <JuceHeader.h>
#include "SelfTest.h"
#include "ScoreTestAccess.h"
#include "../ScoreEditor.h"
#include "../MeasureReadout.h"
#include "../CommandDispatcher.h"

#include <cmath>
#include <functional>
#include <limits>
#include <vector>

//==============================================================================
// D6: the Measure tool.
//
// The pure header (Source/MeasureReadout.h) owns the readout math and its text:
// time difference (s and ms), frequency difference (Hz), the reduced ratio and
// the interval in semitones and cents. The editor rig drives the view-only
// overlay: a drag shows the line and the readout, Shift locks the nearest
// screen axis, right-click and Esc clear it, and nothing ever opens a
// transaction, selects an arc, changes the document revision or publishes a
// snapshot. The tool selector maps id 11 to Measure and draws its icon.

namespace
{
    namespace ms = upic::measure;

    bool closeD (double a, double b, double tol = 1e-9)
    {
        return std::abs (a - b) <= tol * juce::jmax (1.0, juce::jmax (std::abs (a), std::abs (b)));
    }

    struct Rig
    {
        std::vector<upic::Waveform> waves;
        upic::Page page;
        double playhead = 0.0;
        juce::CriticalSection lock;
        ScoreEditor ed;

        upic::CommandDispatcher dispatcher;
        int steps = 0;
        juce::String lastStepLabel;
        int editsStarted = 0, editsEnded = 0, editsCancelled = 0;

        Rig()
        {
            waves.emplace_back (7, "Red", juce::Colours::red);
            page.durationSec = 8.0;

            ed.setModelLock (&lock);
            ed.bind (&page, &waves, &playhead, [this] { dispatcher.reportChange (true); });
            ed.setSize (800, 400);

            dispatcher.install (
                [this]
                {
                    auto m = std::make_unique<upic::PieceModel>();
                    m->pages.push_back (page);
                    m->currentPage = 0;
                    return m;
                },
                [this] (upic::PieceModel&&, const juce::String& label)
                {
                    ++steps;
                    lastStepLabel = label;
                },
                [] (bool) {},
                [] {});

            ed.onEditStart = [this] (const juce::String& what)
            {
                ++editsStarted;
                lastStepLabel = what;
                dispatcher.beginCommand (what);
            };
            ed.onEditEnd = [this] { ++editsEnded; dispatcher.endCommand(); };
            ed.onEditCancel = [this] { ++editsCancelled; dispatcher.cancelCommand(); };
        }
    };

    juce::MouseEvent event (ScoreEditor& ed, juce::Point<float> pos,
                            juce::ModifierKeys mods, bool dragged,
                            juce::Point<float> downPos)
    {
        const auto now = juce::Time::getCurrentTime();
        const auto src = juce::Desktop::getInstance().getMainMouseSource();
        return juce::MouseEvent (src, pos, mods, 1.0f,
                                 0.0f, 0.0f, 0.0f, 0.0f, &ed, &ed, now, downPos, now, 1, dragged);
    }

    void down (ScoreEditor& ed, juce::Point<float> pos,
               juce::ModifierKeys mods = juce::ModifierKeys())
    {
        ed.mouseDown (event (ed, pos, mods, false, pos));
    }

    void drag (ScoreEditor& ed, juce::Point<float> pos, juce::Point<float> downPos,
               juce::ModifierKeys mods = juce::ModifierKeys())
    {
        ed.mouseDrag (event (ed, pos, mods, true, downPos));
    }

    void up (ScoreEditor& ed, juce::Point<float> pos, juce::Point<float> downPos,
             juce::ModifierKeys mods = juce::ModifierKeys())
    {
        ed.mouseUp (event (ed, pos, mods, false, downPos));
    }

    juce::Point<float> screenAt (const ScoreEditor& ed, double t, double f)
    {
        return { ed.timeToX (t), ed.freqToY (f) };
    }

    void measureDrag (ScoreEditor& ed, double t0, double f0, double t1, double f1,
                      juce::ModifierKeys mods = juce::ModifierKeys())
    {
        const auto p0 = screenAt (ed, t0, f0);
        const auto p1 = screenAt (ed, t1, f1);
        down (ed, p0, mods);
        drag (ed, p1, p0, mods);
        up (ed, p1, p0, mods);
    }
}

void upic::runMeasureChecks (upic::SelfTest& t)
{
    auto check = [&t] (bool ok, const juce::String& name, const juce::String& detail = {})
    {
        t.check (ok, name, detail);
    };

    // --- the readout math: octave ------------------------------------------
    {
        const auto r = ms::compute (0.0, 220.0, 0.5, 440.0);
        check (r.valid && closeD (r.dtSeconds, 0.5) && closeD (r.dfHz, 220.0)
               && r.ratioNumerator == 2 && r.ratioDenominator == 1
               && closeD (r.ratio, 2.0) && closeD (r.semitones, 12.0)
               && closeD (r.cents, 1200.0),
               "D6 an octave reads 12 semitones, 1200 cents and ratio 2/1",
               juce::String (r.semitones, 4) + " st, " + juce::String (r.cents, 2) + " ct");

        const auto text = ms::formatReadout (r);
        check (text.find ("dt 0.500 s (500.0 ms)") != std::string::npos
               && text.find ("df 220.00 Hz") != std::string::npos
               && text.find ("ratio 2/1") != std::string::npos
               && text.find ("12.00 st") != std::string::npos
               && text.find ("1200.00 ct") != std::string::npos,
               "D6 the octave's label carries s/ms, Hz, the ratio, st and ct",
               juce::String (text));
    }

    // --- the readout math: fifth -------------------------------------------
    {
        // The exact 3/2 fifth is 701.955 cents; the equal-tempered fifth
        // 2^(7/12) is 700 cents and still reads as the simple fraction 3/2.
        const auto exact = ms::compute (0.0, 220.0, 0.0, 330.0);
        check (exact.valid && exact.ratioNumerator == 3 && exact.ratioDenominator == 2
               && closeD (exact.semitones, 12.0 * std::log2 (1.5))
               && closeD (exact.cents, 1200.0 * std::log2 (1.5)),
               "D6 a 3/2 fifth reads ratio 3/2 and its cents",
               juce::String (exact.cents, 3) + " ct");

        const auto et = ms::compute (0.0, 220.0, 0.0, 220.0 * std::pow (2.0, 7.0 / 12.0));
        check (et.valid && et.ratioNumerator == 3 && et.ratioDenominator == 2
               && closeD (et.semitones, 7.0, 1e-6) && closeD (et.cents, 700.0, 1e-5),
               "D6 the equal-tempered fifth reads 7 semitones / 700 cents and ratio 3/2",
               juce::String (et.cents, 4) + " ct");
    }

    // --- descending intervals, magnitudes and validation -------------------
    {
        const auto low = ms::compute (2.0, 440.0, 1.0, 220.0);
        check (low.valid && closeD (low.dtSeconds, 1.0) && closeD (low.dfHz, 220.0)
               && low.ratioNumerator == 1 && low.ratioDenominator == 2
               && closeD (low.semitones, -12.0) && closeD (low.cents, -1200.0),
               "D6 a descending octave reads ratio 1/2 and negative semitones/cents",
               juce::String (low.semitones, 3) + " st");

        const auto simple = ms::compute (1.0, 220.0, 1.0, 660.0);
        check (simple.ratioNumerator == 3 && simple.ratioDenominator == 1,
               "D6 the ratio is reduced to lowest terms (660/220 = 3/1)");

        long long n = 0, d = 0;
        ms::approximateRatio (1.0, n, d);
        check (n == 1 && d == 1, "D6 a unison ratio is 1/1");

        const auto zero = ms::compute (0.0, 0.0, 1.0, 440.0);
        check (! zero.valid && closeD (zero.dtSeconds, 1.0),
               "D6 a non-positive frequency marks the pitch readout invalid");
        const auto bad = ms::compute (0.0, std::numeric_limits<double>::quiet_NaN(), 1.0, 440.0);
        check (! bad.valid, "D6 a non-finite frequency marks the pitch readout invalid");
        const auto invalidText = ms::formatReadout (zero);
        check (invalidText.find ("n/a") != std::string::npos,
               "D6 an invalid readout prints n/a for the pitch terms",
               juce::String (invalidText));
    }

    // --- the editor rig: the overlay is view-only --------------------------
    {
        Rig rig;
        upic::Arc a;
        a.id = 1;
        a.mode = 0;
        a.waveformId = 7;
        a.points = { { 1.0, 220.0, 1.0f }, { 1.5, 330.0, 1.0f } };
        rig.page.arcs.push_back (a);
        rig.page.nextArcId = 2;
        rig.ed.setSelectedArc (1);
        rig.ed.setTool (ScoreEditor::Measure);

        check (ScoreTestAccess::toolName (rig.ed) == "Measure",
               "D6 the active tool is named Measure");
        check (! ScoreTestAccess::measureShown (rig.ed)
               && ScoreTestAccess::measureText (rig.ed).isEmpty(),
               "D6 no overlay is shown before a drag");

        const auto pA = screenAt (rig.ed, 0.5, 220.0);
        const auto pB = screenAt (rig.ed, 1.0, 440.0);
        down (rig.ed, pA);
        check (ScoreTestAccess::measureShown (rig.ed)
               && ScoreTestAccess::measureDragging (rig.ed)
               && (ScoreTestAccess::measureA (rig.ed) - pA).getDistanceFromOrigin() < 0.01f,
               "D6 a press starts the overlay at the first point");
        drag (rig.ed, pB, pA);
        check (ScoreTestAccess::measureDragging (rig.ed)
               && (ScoreTestAccess::measureB (rig.ed) - pB).getDistanceFromOrigin() < 0.01f,
               "D6 the drag moves the second point");
        up (rig.ed, pB, pA);
        check (ScoreTestAccess::measureShown (rig.ed)
               && ! ScoreTestAccess::measureDragging (rig.ed),
               "D6 the release keeps the overlay shown");

        const auto r = ScoreTestAccess::measureReadout (rig.ed);
        check (r.valid && r.ratioNumerator == 2 && r.ratioDenominator == 1
               && closeD (r.dtSeconds, 0.5, 1e-3) && closeD (r.dfHz, 220.0, 1e-2)
               && closeD (r.semitones, 12.0, 1e-2) && closeD (r.cents, 1200.0, 1.0),
               "D6 the editor's readout matches the canvas's time/pitch mapping",
               juce::String (r.dtSeconds, 4) + " s, " + juce::String (r.dfHz, 2) + " Hz");
        const auto label = ScoreTestAccess::measureText (rig.ed);
        check (label.contains ("ratio 2/1") && label.contains ("dt ")
               && label.contains ("ms") && label.contains ("Hz")
               && label.contains ("st") && label.contains ("ct"),
               "D6 the overlay label carries every readout term", label);

        check (rig.page.arcs.size() == 1 && rig.page.nextArcId == 2
               && rig.steps == 0 && rig.editsStarted == 0 && rig.editsEnded == 0
               && rig.editsCancelled == 0 && ! rig.dispatcher.isCommandOpen()
               && rig.ed.getSelectedArc() == 1,
               "D6 the overlay leaves the page, selection, undo steps and transaction untouched");

        // Esc clears it.
        const bool consumed = rig.ed.keyPressed (juce::KeyPress (juce::KeyPress::escapeKey));
        check (consumed && ! ScoreTestAccess::measureShown (rig.ed)
               && ScoreTestAccess::measureText (rig.ed).isEmpty(),
               "D6 Esc clears the Measure overlay");
        check (rig.page.arcs.size() == 1 && rig.page.nextArcId == 2 && rig.steps == 0
               && rig.editsStarted == 0 && rig.ed.getSelectedArc() == 1,
               "D6 clearing with Esc changes nothing in the model or history");

        // Right-click clears it.
        measureDrag (rig.ed, 0.5, 220.0, 1.0, 440.0);
        check (ScoreTestAccess::measureShown (rig.ed),
               "D6 the second measurement shows its overlay");
        down (rig.ed, pB, juce::ModifierKeys (juce::ModifierKeys::rightButtonModifier));
        up (rig.ed, pB, pB, juce::ModifierKeys (juce::ModifierKeys::rightButtonModifier));
        check (! ScoreTestAccess::measureShown (rig.ed),
               "D6 a right-click clears the Measure overlay");
        check (rig.page.arcs.size() == 1 && rig.page.nextArcId == 2 && rig.steps == 0
               && rig.editsStarted == 0 && rig.ed.getSelectedArc() == 1,
               "D6 right-click clearing changes nothing in the model or history");

        // Changing tool clears it.
        measureDrag (rig.ed, 0.5, 220.0, 1.0, 440.0);
        rig.ed.setTool (ScoreEditor::Line);
        check (! ScoreTestAccess::measureShown (rig.ed),
               "D6 changing tool clears the Measure overlay");

        // Changing layer clears it.
        rig.ed.setTool (ScoreEditor::Measure);
        measureDrag (rig.ed, 0.5, 220.0, 1.0, 440.0);
        rig.ed.setLayer (1);
        check (! ScoreTestAccess::measureShown (rig.ed),
               "D6 changing layer clears the Measure overlay");

        // Re-binding the editor clears it.
        rig.ed.setLayer (0);
        measureDrag (rig.ed, 0.5, 220.0, 1.0, 440.0);
        rig.ed.bind (&rig.page, &rig.waves, &rig.playhead, nullptr);
        check (! ScoreTestAccess::measureShown (rig.ed),
               "D6 re-binding the editor clears the Measure overlay");
    }

    // --- Shift locks the nearer screen axis --------------------------------
    {
        Rig rig;
        rig.ed.setTool (ScoreEditor::Measure);

        const auto shift = juce::ModifierKeys (juce::ModifierKeys::shiftModifier);

        // Mostly horizontal: the second point takes the first point's y.
        measureDrag (rig.ed, 0.5, 440.0, 1.5, 466.0, shift);
        const auto a1 = ScoreTestAccess::measureA (rig.ed);
        const auto b1 = ScoreTestAccess::measureB (rig.ed);
        const auto r1 = ScoreTestAccess::measureReadout (rig.ed);
        check (closeD ((double) a1.y, (double) b1.y)
               && r1.valid && closeD (r1.dfHz, 0.0, 1e-2)
               && closeD (r1.dtSeconds, 1.0, 1e-3),
               "D6 Shift locks a mostly horizontal drag to horizontal",
               juce::String (b1.x - a1.x, 1) + " px, " + juce::String (b1.y - a1.y, 2) + " px");

        // Mostly vertical: the second point takes the first point's x.
        measureDrag (rig.ed, 1.0, 220.0, 1.05, 440.0, shift);
        const auto a2 = ScoreTestAccess::measureA (rig.ed);
        const auto b2 = ScoreTestAccess::measureB (rig.ed);
        const auto r2 = ScoreTestAccess::measureReadout (rig.ed);
        check (closeD ((double) a2.x, (double) b2.x)
               && r2.valid && closeD (r2.dtSeconds, 0.0, 1e-3)
               && r2.ratioNumerator == 2 && r2.ratioDenominator == 1,
               "D6 Shift locks a mostly vertical drag to vertical",
               juce::String (b2.x - a2.x, 2) + " px, " + juce::String (b2.y - a2.y, 1) + " px");
    }

    // --- the drag clamps to the plot ---------------------------------------
    {
        Rig rig;
        rig.ed.setTool (ScoreEditor::Measure);
        const auto pA = screenAt (rig.ed, 1.0, 220.0);
        const auto pOut = juce::Point<float> ((float) rig.ed.getWidth() + 500.0f,
                                              (float) rig.ed.getHeight() + 500.0f);
        down (rig.ed, pA);
        drag (rig.ed, pOut, pA);
        const auto b = ScoreTestAccess::measureB (rig.ed);
        check (b.x <= (float) rig.ed.getWidth() && b.y <= (float) rig.ed.getHeight()
               && ScoreTestAccess::measureShown (rig.ed),
               "D6 the measured second point is clamped to the plot",
               juce::String (b.x, 1) + ", " + juce::String (b.y, 1));
        up (rig.ed, pOut, pA);
    }
}
