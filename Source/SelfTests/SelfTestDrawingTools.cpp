#include "../ExactValue.h"
#include <JuceHeader.h>
#include "SelfTest.h"
#include "ScoreTestAccess.h"
#include "../ScoreEditor.h"
#include "../DrawShapes.h"
#include "../ScoreGestureTheme.h"

#include <cmath>

//==============================================================================
// D2: the shape and curve generators.
//
// The Shape tool is a controller over Source/DrawShapes.h. The samplers are
// pure functions of the drag geometry, so the suite can pin their formulas,
// their sorting/clamping/cap rules and the seeded random walk without a
// gesture. The editor rig then pins the gesture's contract: one commit path,
// one transaction, one arc, and a refusal before mutation at the arc limit.

namespace
{
    struct Rig
    {
        std::vector<upic::Waveform> waves;
        upic::Page page;
        double playhead = 0.0;
        juce::CriticalSection lock;
        ScoreEditor ed;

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

    juce::MouseEvent event (ScoreEditor& ed, juce::Point<float> pos,
                            juce::ModifierKeys mods, bool dragged,
                            juce::Point<float> downPos, int clickCount = 1)
    {
        const auto now = juce::Time::getCurrentTime();
        const auto src = juce::Desktop::getInstance().getMainMouseSource();
        return juce::MouseEvent (src, pos, mods, 1.0f,
                                 0.0f, 0.0f, 0.0f, 0.0f, &ed, &ed, now, downPos, now,
                                 clickCount, dragged);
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

    void click (Rig& rig, juce::Point<float> pos,
                juce::ModifierKeys mods = juce::ModifierKeys())
    {
        down (rig, pos, mods);
        up (rig, pos, pos, mods);
    }

    bool key (Rig& rig, int keyCode)
    {
        return rig.ed.keyPressed (juce::KeyPress (keyCode, juce::ModifierKeys(), 0));
    }

    bool near (double a, double b, double tol = 1.0e-9)
    {
        return std::abs (a - b) <= tol;
    }

    const upic::draw_shapes::Point* pointNear (const std::vector<upic::draw_shapes::Point>& pts,
                                               double x, double tol = 0.015)
    {
        const upic::draw_shapes::Point* best = nullptr;
        double bestD = 1.0e9;
        for (const auto& p : pts)
        {
            const double d = std::abs (p.x - x);
            if (d < bestD) { bestD = d; best = &p; }
        }
        return bestD <= tol ? best : nullptr;
    }
}

void upic::runDrawingToolChecks (upic::SelfTest& t)
{
    auto check = [&t] (bool ok, const juce::String& name, const juce::String& detail = {})
    {
        t.check (ok, name, detail);
    };

    namespace ds = upic::draw_shapes;

    ds::SampleOptions opt;
    opt.durationSec = 8.0;
    opt.pitchLo = 20.0;
    opt.pitchHi = 20000.0;
    opt.plotWidthPx = 800.0f;
    opt.plotHeightPx = 400.0f;

    // --- the exponential glissando ------------------------------------------
    {
        const ds::Point a { 0.2, 0.7 };
        const ds::Point b { 0.8, 0.3 };
        const auto pts = ds::sampleExponential (a, b, opt);

        bool formula = pts.size() >= 2;
        for (const auto& p : pts)
        {
            const double u = (p.x - a.x) / (b.x - a.x);
            formula = formula && near (p.y, a.y + (b.y - a.y) * u, 1.0e-9);
        }
        check (formula, "D2 the exponential glissando is straight in log frequency",
               juce::String ((int) pts.size()) + " points");

        const auto arcs = ds::toArcPoints (pts, opt);
        double firstRate = 0.0;
        bool constantRate = arcs.size() >= 2;
        for (size_t i = 1; i < arcs.size(); ++i)
        {
            const double dt = arcs[i].t - arcs[i - 1].t;
            if (dt <= 1.0e-12) continue;
            const double rate = (std::log2 (arcs[i].freq)
                                 - std::log2 (arcs[i - 1].freq)) / dt;
            if (upic::exactlyEqual (firstRate, 0.0)) firstRate = rate;
            if (std::abs (rate - firstRate) > 1.0e-6) constantRate = false;
        }
        check (constantRate, "D2 the exponential glissando has constant octaves per second",
               juce::String (firstRate, 6) + " oct/s");
    }

    // --- the ellipse --------------------------------------------------------
    {
        const ds::Point a { 0.2, 0.2 };
        const ds::Point b { 0.8, 0.8 };
        const auto up = ds::sampleEllipse (a, b, 0, opt);
        const auto down = ds::sampleEllipse (a, b, -1, opt);
        const auto* top = pointNear (up, 0.5);
        const auto* bottom = pointNear (down, 0.5);
        check (top != nullptr && near (top->y, 0.2, 1.0e-6),
               "D2 the ellipse's upper half touches the box's top",
               top != nullptr ? juce::String (top->y, 4) : juce::String ("no midpoint"));
        check (bottom != nullptr && near (bottom->y, 0.8, 1.0e-6),
               "D2 the ellipse's lower half touches the box's bottom",
               bottom != nullptr ? juce::String (bottom->y, 4) : juce::String ("no midpoint"));
    }

    // --- the parabola -------------------------------------------------------
    {
        const ds::Point a { 0.2, 0.6 };
        const ds::Point b { 0.5, 0.2 };
        const ds::Point c { 0.8, 0.6 };
        const auto pts = ds::sampleParabola (a, b, c, opt);
        const auto* apex = pointNear (pts, 0.5, 0.005);
        check (apex != nullptr && near (apex->y, 0.2, 1.0e-6),
               "D2 the parabola passes through its middle point",
               apex != nullptr ? juce::String (apex->y, 4) : juce::String ("no apex"));

        const auto* shoulder = pointNear (pts, 0.35, 0.01);
        bool formula = shoulder != nullptr;
        if (shoulder != nullptr)
        {
            const double x = shoulder->x;
            const double l0 = ((x - b.x) * (x - c.x)) / ((a.x - b.x) * (a.x - c.x));
            const double l1 = ((x - a.x) * (x - c.x)) / ((b.x - a.x) * (b.x - c.x));
            const double l2 = ((x - a.x) * (x - b.x)) / ((c.x - a.x) * (c.x - b.x));
            formula = near (shoulder->y, a.y * l0 + b.y * l1 + c.y * l2, 1.0e-9);
        }
        check (formula, "D2 the parabola matches the three points' Lagrange curve");
    }

    // --- the circular arc ---------------------------------------------------
    {
        const ds::Point a { 0.2, 0.5 };
        const ds::Point b { 0.5, 0.2 };
        const ds::Point c { 0.8, 0.5 };
        const auto pts = ds::sampleCircleArc (a, b, c, opt);
        const auto* top = pointNear (pts, 0.5, 0.005);
        check (top != nullptr && near (top->y, 0.2, 1.0e-6),
               "D2 the circular arc passes through its three points",
               top != nullptr ? juce::String (top->y, 4) : juce::String ("no apex"));
    }

    {
        const ds::Point a { 0.4, 0.5 - std::sqrt (0.03) };
        const ds::Point b { 0.55, 0.5 + std::sqrt (0.0375) };
        const ds::Point c { 0.65, 0.5 + std::sqrt (0.0175) };
        bool staysPinned = true;
        for (const double dx : { -0.003, 0.0, 0.003 })
        {
            const auto pts = ds::sampleCircleArc (a, b, { c.x + dx, c.y }, opt);
            staysPinned = staysPinned && pts.size() >= 2 && near (pts.front().x, a.x) && near (pts.front().y, a.y);
        }
        check (staysPinned, "D2 a circular preview keeps the first pitch as the cursor crosses circle branches");
    }

    // --- the generators -----------------------------------------------------
    {
        ds::ShapeSettings s;
        s.kind = ds::Kind::Sine;
        s.cycles = 2.0;
        s.phase = 0.25;
        s.direction = 0;

        const ds::Point a { 0.1, 0.2 };
        const ds::Point b { 0.9, 0.8 };
        const auto pts = ds::sampleGenerator (ds::Kind::Sine, a, b, s, opt);
        bool formula = pts.size() >= 16;
        for (const auto& p : pts)
        {
            const double u = (p.x - a.x) / (b.x - a.x);
            const double w = std::sin (juce::MathConstants<double>::twoPi * (2.0 * u + 0.25));
            formula = formula && near (p.y, 0.5 - 0.3 * w, 1.0e-9);
        }
        check (formula, "D2 the sine matches cycles and phase",
               juce::String ((int) pts.size()) + " points");

        for (auto kind : { ds::Kind::Triangle, ds::Kind::Saw, ds::Kind::Square })
        {
            const auto wave = ds::sampleGenerator (kind, a, b, s, opt);
            bool matches = wave.size() >= 16;
            for (const auto& p : wave)
            {
                const double u = (p.x - a.x) / (b.x - a.x);
                const double phase = 2.0 * u + 0.25;
                double expected = 0.0;
                if (kind == ds::Kind::Triangle)
                    expected = 0.5 - 0.3 * (2.0 / juce::MathConstants<double>::pi)
                                        * std::asin (std::sin (juce::MathConstants<double>::twoPi * phase));
                else if (kind == ds::Kind::Saw)
                    expected = 0.5 - 0.3 * 2.0
                                        * (phase - std::floor (phase + 0.5));
                else
                    expected = 0.5 - 0.3 * (std::sin (juce::MathConstants<double>::twoPi * phase) >= 0.0
                                                ? 1.0 : -1.0);
                matches = matches && near (p.y, expected, 1.0e-9);
            }
            check (matches, juce::String ("D2 the ") + ds::kindName (kind)
                                + " generator matches its formula");
        }
    }

    // --- the random walk is reproducible ------------------------------------
    {
        ds::ShapeSettings s;
        s.kind = ds::Kind::RandomWalk;
        s.seed = 1234;
        s.walkStep = 0.2;
        s.direction = 1;

        const ds::Point a { 0.2, 0.2 };
        const ds::Point b { 0.8, 0.8 };
        const auto first = ds::sampleRandomWalk (a, b, s, opt);
        const auto second = ds::sampleRandomWalk (a, b, s, opt);

        bool same = first.size() == second.size() && first.size() >= 16;
        for (size_t i = 0; same && i < first.size(); ++i)
            same = near (first[i].x, second[i].x) && near (first[i].y, second[i].y);
        check (same, "D2 the seeded random walk reproduces the same arc",
               juce::String ((int) first.size()) + " points");

        s.seed = 9999;
        const auto other = ds::sampleRandomWalk (a, b, s, opt);
        bool differs = other.size() == first.size();
        for (size_t i = 0; differs && i < first.size(); ++i)
            if (std::abs (first[i].y - other[i].y) > 1.0e-9) differs = false;
        check (! differs, "D2 a different seed changes the random walk");
    }

    // --- clamped, sorted and capped -----------------------------------------
    {
        ds::SampleOptions capped = opt;
        capped.minSpacingSec = 0.05;
        capped.maxPoints = 3;
        const std::vector<ds::Point> raw = {
            { 1.2, -0.3 }, { 0.5, 0.5 }, { -0.2, 0.8 }, { 0.5, 0.5 }, { 0.9, 1.3 }
        };
        const auto arcs = ds::toArcPoints (raw, capped);

        bool sorted = true, clamped = true;
        for (size_t i = 0; i < arcs.size(); ++i)
        {
            if (i > 0 && arcs[i].t < arcs[i - 1].t) sorted = false;
            if (arcs[i].t < 0.0 || arcs[i].t > capped.durationSec
                || arcs[i].freq < capped.pitchLo || arcs[i].freq > capped.pitchHi)
                clamped = false;
        }
        check (sorted, "D2 the sampled points stay sorted by time");
        check (clamped, "D2 the sampled points stay inside the page");
        check ((int) arcs.size() <= capped.maxPoints && arcs.size() >= 2,
               "D2 the sampled points stay within the cap",
               juce::String ((int) arcs.size()) + " points");
    }

    // --- the tool's gestures ------------------------------------------------
    {
        Rig rig;
        rig.ed.setTool (ScoreEditor::Shape);
        const juce::Point<float> first { 126.0f, 106.0f };
        click (rig, first);
        const auto anchorIsDrawn = [&]
        {
            juce::Image image (juce::Image::RGB, 800, 400, true, juce::SoftwareImageType());
            {
                juce::Graphics graphics (image);
                rig.ed.paint (graphics);
            }
            const auto accent = juce::Colour (upic::score_gesture_theme::look().marqueeBorder);
            for (int x = 122; x <= 130; ++x)
                for (int y = 102; y <= 110; ++y)
                    if (image.getPixelAt (x, y) == accent) return true;
            return false;
        };

        bool remainsVisible = anchorIsDrawn();
        for (int dx = 1; dx <= 7; ++dx)
        {
            const auto hover = first.translated ((float) dx, (float) (dx % 3 - 1));
            rig.ed.mouseMove (event (rig.ed, hover, {}, false, first));
            remainsVisible = anchorIsDrawn() && remainsVisible;
        }
        check (remainsVisible && rig.page.arcs.empty(),
               "D2 the first click stays visibly pinned during the first pixels of cursor movement");
    }

    {
        Rig rig;
        rig.ed.setSnap (false);
        rig.ed.setTool (ScoreEditor::Shape);

        click (rig, { 100.0f, 100.0f });
        click (rig, { 200.0f, 60.0f });
        click (rig, { 300.0f, 100.0f });

        check (rig.page.arcs.size() == 1,
               "D2 a three-point shape commits one arc",
               juce::String (rig.page.arcs.size()));
        check (rig.editsStarted == 1 && rig.editsEnded == 1
               && rig.lastLabel == "Draw a shape",
               "D2 the shape is one undo transaction, labelled",
               rig.lastLabel + " (" + juce::String (rig.editsStarted) + "/"
                   + juce::String (rig.editsEnded) + ")");
        check (! rig.page.arcs.empty()
               && ScoreTestAccess::lastArcPointsSorted (rig.ed),
               "D2 the committed shape's points are time-ordered");
        if (! rig.page.arcs.empty())
            check (rig.page.arcs.front().points.size() >= 2,
                   "D2 the committed shape keeps its curve",
                   juce::String ((int) rig.page.arcs.front().points.size()) + " points");
    }

    {
        Rig rig;
        rig.ed.setSnap (false);
        rig.ed.setTool (ScoreEditor::Shape);
        ds::ShapeSettings s;
        s.kind = ds::Kind::Sine;
        s.cycles = 3.0;
        rig.ed.setShapeSettings (s);

        const juce::Point<float> p0 (100.0f, 100.0f);
        const juce::Point<float> p1 (500.0f, 300.0f);
        down (rig, p0);
        drag (rig, p1, p0);
        up (rig, p1, p0);

        check (rig.page.arcs.size() == 1,
               "D2 a generator drag commits one arc",
               juce::String (rig.page.arcs.size()));
        check (rig.editsStarted == 1 && rig.editsEnded == 1
               && rig.lastLabel == "Draw a curve",
               "D2 the generator is one undo transaction, labelled",
               rig.lastLabel + " (" + juce::String (rig.editsStarted) + "/"
                   + juce::String (rig.editsEnded) + ")");
        check (ScoreTestAccess::lastArcPointsSorted (rig.ed),
               "D2 the committed generator's points are time-ordered");
    }

    {
        // the arc limit refuses a shape before it mutates the page
        Rig rig;
        for (int i = 1; i <= upic::limits::kMaxArcsPerPage; ++i)
            rig.addPointArc (i, 1.0, 440.0);
        const int nextBefore = rig.page.nextArcId;
        rig.ed.setSnap (false);
        rig.ed.setTool (ScoreEditor::Shape);
        ds::ShapeSettings s;
        s.kind = ds::Kind::Sine;
        rig.ed.setShapeSettings (s);

        const juce::Point<float> p0 (100.0f, 100.0f);
        const juce::Point<float> p1 (400.0f, 250.0f);
        down (rig, p0);
        drag (rig, p1, p0);
        up (rig, p1, p0);

        check ((int) rig.page.arcs.size() == upic::limits::kMaxArcsPerPage
               && rig.page.nextArcId == nextBefore && rig.editsEnded == 0,
               "D2 a shape at the arc limit is refused before mutating the page",
               juce::String ((int) rig.page.arcs.size()) + " arcs");
        check (rig.lastNotice == "This page already holds "
                   + juce::String (upic::limits::kMaxArcsPerPage)
                   + " arcs (the limit) - delete one before drawing another",
               "D2 the refused shape says why", rig.lastNotice);
    }

    {
        // the magnets apply to the sampled points too: a hard chromatic snap
        // turns the generator into the staircase the engine reads.
        Rig rig;
        rig.ed.setTool (ScoreEditor::Shape);
        ds::ShapeSettings s;
        s.kind = ds::Kind::Sine;
        s.cycles = 2.0;
        rig.ed.setShapeSettings (s);

        const juce::Point<float> p0 (100.0f, 100.0f);
        const juce::Point<float> p1 (500.0f, 300.0f);
        down (rig, p0);
        drag (rig, p1, p0);
        up (rig, p1, p0);

        check (! rig.page.arcs.empty()
               && ScoreTestAccess::lastArcHasStaircase (rig.ed),
               "D2 snapping and quantisation apply to the committed curve");
    }

    {
        // Esc cancels a three-point shape and leaves no transaction
        Rig rig;
        rig.ed.setSnap (false);
        rig.ed.setTool (ScoreEditor::Shape);
        click (rig, { 100.0f, 100.0f });
        click (rig, { 200.0f, 60.0f });
        check (key (rig, juce::KeyPress::escapeKey),
               "D2 Esc is consumed by the shape in progress");
        check (rig.page.arcs.empty() && rig.editsEnded == 0,
               "D2 Esc cancels the shape and leaves the page untouched",
               juce::String (rig.page.arcs.size()) + " arcs");
    }

    {
        // right-click cancels a shape in progress first
        Rig rig;
        rig.ed.setSnap (false);
        rig.ed.setTool (ScoreEditor::Shape);
        const juce::ModifierKeys right (juce::ModifierKeys::rightButtonModifier);
        click (rig, { 100.0f, 100.0f });
        click (rig, { 200.0f, 60.0f }, right);

        check (rig.page.arcs.empty() && rig.editsEnded == 0,
               "D2 right-click cancels the shape in progress",
               juce::String (rig.page.arcs.size()) + " arcs");
    }
}
