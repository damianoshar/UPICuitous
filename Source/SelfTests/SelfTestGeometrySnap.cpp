#include "HostTestAccess.h"
#include "../ExactValue.h"
#include <JuceHeader.h>
#include "SelfTest.h"
#include "SelfTestAccess.h"
#include "../ScoreEditor.h"
#include "../ScoreEditingTools.h"
#include "../GeometrySnap.h"
#include "../MeasureReadout.h"
#include "../Sieve.h"
#include "../CommandDispatcher.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <memory>
#include <vector>

//==============================================================================
// D7: geometry magnets, Shift's 0/45/90 angle lock and the guide layers.
//
// The pure header (Source/GeometrySnap.h) owns the target kinds, the priority
// ladder and the screen-space radius: the geometry wins over a nearer target
// of a lower-priority kind, radius edges are inclusive, invalid targets and
// pointers are skipped, and stickiness blends the snapped result (a line
// target moves only its own axis). The editor rig sees the same rules through
// its targets and quantiser: a stroke point near an endpoint lands exactly on
// it while nothing else moves, outside the radius the old grid runs unchanged,
// the marker names the target, Shift locks the Line, Polyline and Stamp tools
// and suppresses the magnet on the gesture, and the Measure readout carries
// the snapped kinds without touching the model. The shell's guide commands
// each take one transaction, one undo step and one snapshot; the snapshot
// carries the guides by value and the page refuses a guide past its limit.

namespace
{
    namespace gs = upic::geom_snap;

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

        void addArc (int id, std::vector<upic::ArcPoint> pts, int mode = 0)
        {
            upic::Arc a;
            a.id = id;
            a.mode = mode;
            a.waveformId = 7;
            a.points = std::move (pts);
            page.arcs.push_back (a);
            if (id >= page.nextArcId) page.nextArcId = id + 1;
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

    void click (ScoreEditor& ed, juce::Point<float> pos,
                juce::ModifierKeys mods = juce::ModifierKeys(), int clickCount = 1)
    {
        ed.mouseDown (event (ed, pos, mods, false, pos, clickCount));
        ed.mouseUp (event (ed, pos, mods, false, pos, clickCount));
    }

    bool key (ScoreEditor& ed, int keyCode)
    {
        return ed.keyPressed (juce::KeyPress (keyCode, juce::ModifierKeys(), 0));
    }

    juce::Point<float> screenAt (const ScoreEditor& ed, double t, double f)
    {
        return { ed.timeToX (t), ed.freqToY (f) };
    }
}

void upic::runGeometrySnapChecks (upic::SelfTest& t)
{
    auto check = [&t] (bool ok, const juce::String& name, const juce::String& detail = {})
    {
        t.check (ok, name, detail);
    };

    // --- the helper: the kind vocabulary and the priority ladder -----------
    {
        using K = gs::Kind;
        check (juce::String (gs::kindName (K::arcEndpoint)) == "arc endpoint"
               && juce::String (gs::kindName (K::arcPoint)) == "arc point"
               && juce::String (gs::kindName (K::intersection)) == "intersection"
               && juce::String (gs::kindName (K::guide)) == "guide"
               && juce::String (gs::kindName (K::playhead)) == "playhead"
               && juce::String (gs::kindName (K::zoneBorder)) == "zone border"
               && juce::String (gs::kindName (K::pageEdge)) == "page edge"
               && juce::String (gs::kindName (K::none)) == "none",
               "D7 the snap kinds have their short tags");

        check (gs::priorityOf (K::arcEndpoint) == 1 && gs::priorityOf (K::arcPoint) == 2
               && gs::priorityOf (K::intersection) == 3 && gs::priorityOf (K::guide) == 4
               && gs::priorityOf (K::playhead) == 5 && gs::priorityOf (K::zoneBorder) == 6
               && gs::priorityOf (K::pageEdge) == 7 && gs::priorityOf (K::none) == 100,
               "D7 the priority ladder ranks arc endpoint first and page edge last");
    }

    // --- the helper: the pitch floor and the screen-space distance ---------
    {
        check (closeD (gs::safeLog2Freq (0.25), 0.0) && closeD (gs::safeLog2Freq (1.0), 0.0)
               && closeD (gs::safeLog2Freq (8.0), 3.0),
               "D7 safeLog2Freq floors the pitch at 1 Hz");

        const gs::Scale sc { 100.0, 200.0, 8.0 };
        const auto pt = gs::Target::point (gs::Kind::arcEndpoint, 2.0, 440.0);
        check (closeD (gs::distancePx (pt, 2.03, 440.0, sc), 3.0)
               && closeD (gs::distancePx (pt, 2.0, 440.0 * std::pow (2.0, 0.01), sc), 2.0, 1e-6),
               "D7 a point's screen distance uses the time and log-pitch scales");

        const auto vline = gs::Target::verticalLine (gs::Kind::guide, 2.0);
        check (closeD (gs::distancePx (vline, 2.05, 100.0, sc), 5.0),
               "D7 a vertical line's distance depends only on time");
        const auto hline = gs::Target::horizontalLine (gs::Kind::guide, 440.0);
        check (closeD (gs::distancePx (hline, 6.0, 440.0 * std::pow (2.0, 0.02), sc), 4.0, 1e-6),
               "D7 a horizontal line's distance depends only on pitch");

        const gs::Scale bad { 0.0, std::numeric_limits<double>::quiet_NaN(), 8.0 };
        check (closeD (gs::distancePx (pt, 2.5, 440.0, bad), 0.5),
               "D7 invalid scale factors fall back to one pixel per unit");
    }

    // --- the helper: radius, priority, ties and invalid input --------------
    {
        const gs::Scale sc { 8.0, 8.0, 8.0 };
        const gs::Target pt = gs::Target::point (gs::Kind::arcPoint, 1.0, 440.0);

        const auto atEdge = gs::snap (&pt, 1, 2.0, 440.0, sc);
        const auto outside = gs::snap (&pt, 1, 2.0 + 1.0 / 64.0, 440.0, sc);
        check (atEdge.snapped && closeD (atEdge.distancePx, 8.0),
               "D7 a target exactly on the radius still snaps");
        check (! outside.snapped,
               "D7 a target just outside the radius does not snap");
        check (gs::snap (&pt, 1, 1.0, 880.0, sc).snapped
               && ! gs::snap (&pt, 1, 1.0, 440.0 * std::pow (2.0, 1.1), sc).snapped,
               "D7 the pitch radius is measured in screen pixels too");

        std::vector<gs::Target> ts;
        ts.push_back (gs::Target::point (gs::Kind::arcPoint, 1.01, 440.0));
        ts.push_back (gs::Target::point (gs::Kind::arcEndpoint, 1.07, 440.0));
        auto r = gs::snap (ts, 1.0, 440.0, sc);
        check (r.snapped && r.target.kind == gs::Kind::arcEndpoint,
               "D7 a higher-priority kind in range beats a nearer lower-priority target",
               juce::String (gs::kindName (r.target.kind)));

        const auto byPtr = gs::snap (ts.data(), ts.size(), 1.0, 440.0, sc);
        check (byPtr.snapped && byPtr.target.kind == r.target.kind
               && closeD (byPtr.distancePx, r.distancePx)
               && closeD (byPtr.target.t, r.target.t),
               "D7 the container overload matches the pointer overload");

        std::vector<gs::Target> near;
        near.push_back (gs::Target::point (gs::Kind::arcPoint, 1.0625, 440.0));
        near.push_back (gs::Target::point (gs::Kind::arcPoint, 1.03125, 440.0));
        r = gs::snap (near, 1.0, 440.0, sc);
        check (r.snapped && closeD (r.target.t, 1.03125),
               "D7 within one kind the nearest target wins");

        std::vector<gs::Target> tie;
        tie.push_back (gs::Target::point (gs::Kind::arcPoint, 1.015625, 440.0));
        tie.push_back (gs::Target::point (gs::Kind::arcPoint, 0.984375, 440.0));
        r = gs::snap (tie, 1.0, 440.0, sc);
        check (r.snapped && closeD (r.target.t, 1.015625),
               "D7 a tie within a kind keeps the earlier target");

        gs::Target none;
        none.kind = gs::Kind::none;
        none.t = 1.0;
        none.f = 440.0;
        check (! gs::snap (&none, 1, 1.0, 440.0, sc).snapped,
               "D7 a Kind::none candidate is skipped");

        const double nan = std::numeric_limits<double>::quiet_NaN();
        const double inf = std::numeric_limits<double>::infinity();
        std::vector<gs::Target> bads { gs::Target::point (gs::Kind::arcPoint, nan, 440.0),
                                       gs::Target::horizontalLine (gs::Kind::guide, inf) };
        check (! gs::snap (bads, 1.0, 440.0, sc).snapped,
               "D7 non-finite targets are skipped");
        check (! gs::snap (&pt, 1, nan, 440.0, sc).snapped
               && ! gs::snap (&pt, 1, 1.0, inf, sc).snapped,
               "D7 a non-finite pointer does not snap");
        check (! gs::snap ((const gs::Target*) nullptr, 1, 1.0, 440.0, sc).snapped,
               "D7 a null target list does not snap");

        const gs::Scale negRadius { 8.0, 8.0, -4.0 };
        check (! gs::snap (&pt, 1, 1.5, 440.0, negRadius).snapped
               && gs::snap (&pt, 1, 1.0, 440.0, negRadius).snapped,
               "D7 an invalid radius collapses to an exact hit");

        const gs::Scale unit { 0.0, 1.0, 8.0 };
        check (gs::snap (&pt, 1, 1.5, 440.0, unit).snapped,
               "D7 a zero time scale still snaps through the fallback scale");
    }

    // --- the helper: stickiness blending -----------------------------------
    {
        const gs::Scale sc { 8.0, 8.0, 8.0 };
        const gs::Target pt = gs::Target::point (gs::Kind::arcPoint, 2.0, 400.0);
        const auto r = gs::snap (&pt, 1, 2.05, 420.0, sc);
        check (r.snapped, "D7 the blend setup snaps");

        double tb = 2.05, fb = 420.0;
        gs::blend (r, tb, fb, 0.5);
        check (closeD (tb, 2.025) && closeD (fb, 410.0),
               "D7 stickiness 0.5 blends halfway to the target");

        double tz = 2.05, fz = 420.0;
        gs::blend (r, tz, fz, 0.0);
        check (upic::exactlyEqual (tz, 2.05) && upic::exactlyEqual (fz, 420.0),
               "D7 stickiness 0 leaves the pointer free");

        double th = 2.05, fh = 420.0;
        gs::blend (r, th, fh, 4.0);
        check (closeD (th, 2.0) && closeD (fh, 400.0),
               "D7 stickiness above 1 clamps to an exact snap");

        const gs::Result miss;
        double tm = 2.05, fm = 420.0;
        gs::blend (miss, tm, fm, 1.0);
        check (upic::exactlyEqual (tm, 2.05) && upic::exactlyEqual (fm, 420.0),
               "D7 blending an unsnapped result does nothing");

        const gs::Target vl = gs::Target::verticalLine (gs::Kind::guide, 3.0);
        const auto rv = gs::snap (&vl, 1, 3.05, 420.0, sc);
        double tv = 3.05, fv = 420.0;
        gs::blend (rv, tv, fv, 0.5);
        check (rv.snapped && closeD (tv, 3.025) && upic::exactlyEqual (fv, 420.0),
               "D7 a vertical line blend moves only time");

        const gs::Target hl = gs::Target::horizontalLine (gs::Kind::guide, 400.0);
        const auto rh = gs::snap (&hl, 1, 3.05, 420.0, sc);
        double tl = 3.05, fl = 420.0;
        gs::blend (rh, tl, fl, 0.5);
        check (rh.snapped && upic::exactlyEqual (tl, 3.05) && closeD (fl, 410.0),
               "D7 a horizontal line blend moves only pitch");
    }

    // --- the editor: the target collection ---------------------------------
    {
        Rig rig;
        rig.addArc (1, { { 1.0, 220.0, 1.0f }, { 2.0, 440.0, 1.0f }, { 5.0, 880.0, 1.0f } }, 0);
        rig.addArc (2, { { 1.5, 300.0, 1.0f }, { 3.5, 600.0, 1.0f } }, 1);
        rig.page.guides.push_back ({ true, 3.0 });
        rig.page.guides.push_back ({ false, 500.0 });
        upic::SieveZone z;
        z.id = 1; z.t0 = 6.0; z.t1 = 7.0; z.f0 = 100.0; z.f1 = 200.0;
        rig.page.zones.push_back (z);
        rig.playhead = 4.0;
        rig.ed.setTool (ScoreEditor::Draw);

        check (! SelfTestAccess::snapToGeometryState (rig.ed),
               "D7 the geometry magnet starts off");
        check (! SelfTestAccess::snapMarkerShown (rig.ed),
               "D7 no snap marker is shown while the magnet is off");

        rig.ed.setSnapToGeometry (true);
        check (SelfTestAccess::snapToGeometryState (rig.ed),
               "D7 setSnapToGeometry turns the magnet on");

        const auto targets = SelfTestAccess::geometryTargets (rig.ed);
        check (targets.size() == 14,
               "D7 the targets are the current layer's arc points, the guides, the playhead, the zone borders and the page edges",
               juce::String ((int) targets.size()) + " targets");

        auto hasPoint = [&targets] (gs::Kind k, double tt, double ff)
        {
            for (const auto& x : targets)
                if (! x.line && x.kind == k && closeD (x.t, tt) && closeD (x.f, ff))
                    return true;
            return false;
        };
        auto hasLine = [&targets] (gs::Kind k, bool vertical, double value)
        {
            for (const auto& x : targets)
                if (x.line && x.vertical == vertical && x.kind == k
                    && closeD (vertical ? x.t : x.f, value))
                    return true;
            return false;
        };

        check (hasPoint (gs::Kind::arcEndpoint, 1.0, 220.0)
               && hasPoint (gs::Kind::arcEndpoint, 5.0, 880.0)
               && hasPoint (gs::Kind::arcPoint, 2.0, 440.0),
               "D7 an arc's first and last points are endpoints and the rest are arc points");
        check (! hasPoint (gs::Kind::arcPoint, 1.5, 300.0)
               && ! hasPoint (gs::Kind::arcEndpoint, 3.5, 600.0),
               "D7 arcs on another layer are not targets");
        check (hasLine (gs::Kind::guide, true, 3.0)
               && hasLine (gs::Kind::guide, false, 500.0),
               "D7 the user guides are line targets");
        check (hasLine (gs::Kind::playhead, true, 4.0),
               "D7 the playhead is a vertical target inside the page");
        check (hasLine (gs::Kind::zoneBorder, true, 6.0)
               && hasLine (gs::Kind::zoneBorder, true, 7.0)
               && hasLine (gs::Kind::zoneBorder, false, 100.0)
               && hasLine (gs::Kind::zoneBorder, false, 200.0),
               "D7 a zone contributes its four borders");
        const auto& pg = rig.page;
        check (hasLine (gs::Kind::pageEdge, true, 0.0)
               && hasLine (gs::Kind::pageEdge, true, pg.durationSec)
               && hasLine (gs::Kind::pageEdge, false, pg.pitchLo)
               && hasLine (gs::Kind::pageEdge, false, pg.pitchHi),
               "D7 the page contributes its four edges");

        rig.playhead = -1.0;
        check (SelfTestAccess::geometryTargetCount (rig.ed) == 13,
               "D7 a playhead before the page is not a target");
        rig.playhead = 9.0;
        check (SelfTestAccess::geometryTargetCount (rig.ed) == 13,
               "D7 a playhead past the page is not a target");
        rig.playhead = std::numeric_limits<double>::quiet_NaN();
        check (SelfTestAccess::geometryTargetCount (rig.ed) == 13,
               "D7 a non-finite playhead is not a target");
        rig.playhead = 4.0;

        rig.ed.setLayer (1);
        check (SelfTestAccess::geometryTargetCount (rig.ed) == 13,
               "D7 switching layer swaps which arcs contribute targets");
        const auto layerTargets = SelfTestAccess::geometryTargets (rig.ed);
        bool otherLayerHasArc = false;
        for (const auto& x : layerTargets)
            if (x.kind == gs::Kind::arcEndpoint && closeD (x.t, 1.5) && closeD (x.f, 300.0))
                otherLayerHasArc = true;
        check (otherLayerHasArc,
               "D7 the newly active layer's arcs become the arc targets");
    }

    // --- the editor: snapping, stickiness and the grid ---------------------
    {
        Rig rig;
        rig.addArc (1, { { 2.0, 440.0, 1.0f } }, 0);
        rig.ed.setTool (ScoreEditor::Draw);

        double timeSec = 2.03, f = 442.0;
        gs::Kind k = gs::Kind::arcPoint;
        const bool offHit = SelfTestAccess::geometrySnapPoint (rig.ed, timeSec, f, &k);
        check (! offHit && upic::exactlyEqual (timeSec, 2.03) && upic::exactlyEqual (f, 442.0) && k == gs::Kind::none,
               "D7 the geometry magnet does nothing while it is off");

        rig.ed.setSnapToGeometry (true);
        k = gs::Kind::none;
        bool hit = SelfTestAccess::geometrySnapPoint (rig.ed, timeSec, f, &k);
        check (hit && k == gs::Kind::arcEndpoint && closeD (timeSec, 2.0) && closeD (f, 440.0),
               "D7 a pointer inside the radius snaps to the arc endpoint",
               juce::String (timeSec, 4) + " s, " + juce::String (f, 2) + " Hz");

        rig.ed.setStickiness (0.5);
        double ts = 2.03, fs = 442.0;
        hit = SelfTestAccess::geometrySnapPoint (rig.ed, ts, fs, &k);
        check (hit && closeD (ts, 2.015) && closeD (fs, 441.0),
               "D7 a soft stickiness blends halfway to the target",
               juce::String (ts, 5) + " s, " + juce::String (fs, 2) + " Hz");
        rig.ed.setStickiness (0.0);
        double tz = 2.03, fz = 442.0;
        hit = SelfTestAccess::geometrySnapPoint (rig.ed, tz, fz, &k);
        check (hit && upic::exactlyEqual (tz, 2.03) && upic::exactlyEqual (fz, 442.0) && k == gs::Kind::arcEndpoint,
               "D7 stickiness 0 reports the target yet leaves the point free");
        rig.ed.setStickiness (1.0);

        double tm = 4.0, fm = 2000.0;
        k = gs::Kind::arcEndpoint;
        hit = SelfTestAccess::geometrySnapPoint (rig.ed, tm, fm, &k);
        check (! hit && upic::exactlyEqual (tm, 4.0) && upic::exactlyEqual (fm, 2000.0) && k == gs::Kind::none,
               "D7 a pointer outside the radius stays unsnapped");
        double ta = 4.0, fa = 2000.0, tb = 4.0, fb = 2000.0;
        SelfTestAccess::quantizeXY (rig.ed, ta, fa, true);
        SelfTestAccess::quantizeXY (rig.ed, tb, fb, false);
        check (upic::exactlyEqual (ta, tb) && upic::exactlyEqual (fa, fb),
               "D7 outside the radius quantizeXY matches the ordinary grid path");

        Rig g2;
        g2.addArc (1, { { 1.3, 445.0, 1.0f } }, 0);
        g2.ed.setSnapToGeometry (true);
        g2.ed.setTimeGrid (1.0);
        double tg = 1.31, fg = 446.0;
        SelfTestAccess::quantizeXY (g2.ed, tg, fg, true);
        double tn = 1.31, fn = 446.0;
        SelfTestAccess::quantizeXY (g2.ed, tn, fn, false);
        check (closeD (tg, 1.3) && closeD (fg, 445.0),
               "D7 in range the geometry target wins over the coarse grid",
               juce::String (tg, 4) + " s, " + juce::String (fg, 2) + " Hz");
        check (closeD (tn, 1.0) && std::abs (fn - 445.0) > 1.0,
               "D7 without geometry the coarse grid snaps to the second and a semitone",
               juce::String (tn, 4) + " s, " + juce::String (fn, 2) + " Hz");
    }

    // --- the editor: the committed stroke snaps its point only -------------
    {
        Rig rig;
        rig.addArc (1, { { 2.0, 440.0, 1.0f } }, 0);
        rig.ed.setSnapToGeometry (true);
        rig.ed.setTool (ScoreEditor::Draw);
        rig.ed.setFineDrawing (true);

        const auto p0 = screenAt (rig.ed, 0.5, 440.0);
        const auto p1 = screenAt (rig.ed, 2.02, 442.0);
        const bool added = SelfTestAccess::commitStroke (rig.ed, { p0, p1 });
        check (added && rig.page.arcs.size() == 2
               && rig.page.arcs.front().points.size() == 1
               && closeD (rig.page.arcs.front().points.front().t, 2.0)
               && closeD (rig.page.arcs.front().points.front().freq, 440.0),
               "D7 the stroke commits beside the target arc and leaves the target untouched");

        const auto& pts = rig.page.arcs.back().points;
        check (pts.size() == 2 && SelfTestAccess::lastArcPointsSorted (rig.ed)
               && std::abs (pts[0].t - 0.5) < 1e-4
               && std::abs (pts[0].freq - 440.0) < 1.0
               && closeD (pts[1].t, 2.0) && closeD (pts[1].freq, 440.0),
               "D7 the stroke's point near the target lands exactly on it and the other point stays put",
               juce::String ((int) pts.size()) + " pts");
        check (! SelfTestAccess::lastArcHasStaircase (rig.ed)
               && rig.page.nextArcId == 3
               && rig.ed.getSelectedArc() == 2,
               "D7 the geometry-snapped stroke makes no staircase and selects the new arc");
    }

    // --- the editor: the marker --------------------------------------------
    {
        Rig rig;
        rig.addArc (1, { { 2.0, 440.0, 1.0f } }, 0);
        rig.page.guides.push_back ({ true, 3.0 });
        rig.ed.setSnapToGeometry (true);
        rig.ed.setTool (ScoreEditor::Draw);

        const auto near = screenAt (rig.ed, 2.03, 442.0);
        down (rig.ed, near);
        check (SelfTestAccess::snapMarkerShown (rig.ed)
               && SelfTestAccess::snapMarkerLabel (rig.ed) == "arc endpoint"
               && (SelfTestAccess::snapMarkerPos (rig.ed) - screenAt (rig.ed, 2.0, 440.0)).getDistanceFromOrigin() < 0.01f,
               "D7 the snap marker sits on the geometry target and names its kind",
               SelfTestAccess::snapMarkerLabel (rig.ed));
        rig.ed.setSnap (false);
        check (! SelfTestAccess::snapMarkerShown (rig.ed),
               "D7 turning Snap off clears the marker");
        rig.ed.setSnap (true);
        up (rig.ed, near, near);
        check (! SelfTestAccess::snapMarkerShown (rig.ed),
               "D7 releasing the gesture clears the marker");

        const auto nearLine = screenAt (rig.ed, 3.03, 1000.0);
        down (rig.ed, nearLine);
        const auto mp = SelfTestAccess::snapMarkerPos (rig.ed);
        check (SelfTestAccess::snapMarkerShown (rig.ed)
               && SelfTestAccess::snapMarkerLabel (rig.ed) == "guide"
               && std::abs ((double) mp.x - (double) rig.ed.timeToX (3.0)) < 0.01
               && std::abs ((double) mp.y - (double) rig.ed.freqToY (1000.0)) < 0.01,
               "D7 a vertical guide's marker sits on the line at the pointer's pitch");
        up (rig.ed, nearLine, nearLine);

        const auto away = screenAt (rig.ed, 6.0, 5000.0);
        down (rig.ed, away);
        check (! SelfTestAccess::snapMarkerShown (rig.ed),
               "D7 a pointer away from every target shows no marker");
        up (rig.ed, away, away);

        rig.ed.setSnapToGeometry (false);
        check (! SelfTestAccess::snapMarkerShown (rig.ed),
               "D7 turning Snap to geometry off clears the marker");
    }

    // --- the editor: Shift's angle lock on the Line tool -------------------
    {
        Rig rig;
        rig.addArc (1, { { 2.0, 440.0, 1.0f } }, 0);
        rig.ed.setSnapToGeometry (true);
        rig.ed.setTool (ScoreEditor::Line);

        const auto a = screenAt (rig.ed, 1.0, 440.0);
        const auto b = screenAt (rig.ed, 2.02, 442.0);
        down (rig.ed, a);
        drag (rig.ed, b, a);
        up (rig.ed, b, a);
        const auto& pts = rig.page.arcs.back().points;
        check (rig.page.arcs.size() == 2 && ! pts.empty()
               && closeD (pts.back().t, 2.0) && closeD (pts.back().freq, 440.0)
               && ! SelfTestAccess::angleLockedGesture (rig.ed),
               "D7 a plain Line drag snaps its endpoint to the arc endpoint");

        Rig sh;
        sh.addArc (1, { { 2.0, 440.0, 1.0f } }, 0);
        sh.ed.setSnapToGeometry (true);
        sh.ed.setTool (ScoreEditor::Line);
        const auto shift = juce::ModifierKeys (juce::ModifierKeys::shiftModifier);
        const auto c = screenAt (sh.ed, 1.0, 440.0);
        const auto d = screenAt (sh.ed, 2.02, 442.0);
        const auto expected = upic::score_tools::constrainAngle45 (c, d);
        const double expectedT = sh.ed.xToTime (expected.x);
        down (sh.ed, c);
        drag (sh.ed, d, c, shift);
        up (sh.ed, d, c, shift);
        const auto& sp = sh.page.arcs.back().points;
        check (sh.page.arcs.size() == 2 && ! sp.empty()
               && std::abs (sp.back().t - expectedT) < 1e-3
               && std::abs (sp.back().t - 2.0) > 0.01
               && std::abs (sp.back().freq - 440.0) < 1.0
               && ! SelfTestAccess::angleLockedGesture (sh.ed),
               "D7 Shift locks the Line to 45-degree steps and keeps the geometry magnet off the gesture",
               juce::String (sp.back().t, 4) + " s");
    }

    // --- the editor: Shift's angle lock on the Polyline tool ---------------
    {
        Rig sh;
        sh.addArc (1, { { 2.0, 440.0, 1.0f } }, 0);
        sh.ed.setSnapToGeometry (true);
        sh.ed.setTool (ScoreEditor::Polyline);
        const auto shift = juce::ModifierKeys (juce::ModifierKeys::shiftModifier);

        const auto p0 = screenAt (sh.ed, 1.0, 440.0);
        const auto p1 = screenAt (sh.ed, 2.02, 442.0);
        click (sh.ed, p0);
        click (sh.ed, p1, shift);
        check (SelfTestAccess::angleLockedGesture (sh.ed),
               "D7 a Shift polyline vertex marks the gesture angle-locked");
        key (sh.ed, juce::KeyPress::returnKey);
        check (sh.page.arcs.size() == 2 && ! SelfTestAccess::angleLockedGesture (sh.ed),
               "D7 finishing the polyline clears the angle lock");
        const auto& pts = sh.page.arcs.back().points;
        check (pts.size() == 2
               && std::abs (pts[1].t - 2.02) < 0.02
               && std::abs (pts[1].t - 2.0) > 0.01
               && std::abs (pts[1].freq - 440.0) < 1.0,
               "D7 the Shift polyline vertex is constrained to the anchor's pitch and not geometry-snapped",
               juce::String (pts[1].t, 4) + " s");

        Rig plain;
        plain.addArc (1, { { 2.0, 440.0, 1.0f } }, 0);
        plain.ed.setSnapToGeometry (true);
        plain.ed.setTool (ScoreEditor::Polyline);
        click (plain.ed, screenAt (plain.ed, 1.0, 440.0));
        click (plain.ed, screenAt (plain.ed, 2.02, 442.0));
        key (plain.ed, juce::KeyPress::returnKey);
        const auto& pp = plain.page.arcs.back().points;
        check (plain.page.arcs.size() == 2 && pp.size() == 2
               && closeD (pp[1].t, 2.0) && closeD (pp[1].freq, 440.0),
               "D7 a plain polyline vertex snaps to the arc endpoint");
    }

    // --- the editor: Shift's angle lock on the Stamp tool ------------------
    {
        Rig rig;
        rig.addArc (1, { { 1.0, 220.0, 1.0f }, { 2.0, 220.0, 1.0f } }, 0);
        rig.ed.setSelectedArc (1);
        rig.ed.setSnapToGeometry (true);
        upic::stamp::StampSettings ss;
        ss.spacingMode = upic::stamp::SpacingMode::Seconds;
        ss.spacingSeconds = 0.5;
        ss.maxCopies = 16;
        rig.ed.setStampSettings (ss);
        rig.ed.setTool (ScoreEditor::Stamp);

        const auto anchor = screenAt (rig.ed, 1.5, 220.0);
        const auto raw = screenAt (rig.ed, 2.5, 400.0);
        const auto shift = juce::ModifierKeys (juce::ModifierKeys::shiftModifier);
        const auto expected = upic::score_tools::constrainAngle45 (anchor, raw);
        const double expectedT = rig.ed.xToTime (expected.x);
        down (rig.ed, anchor);
        drag (rig.ed, raw, anchor, shift);
        const bool lockedDuringDrag = SelfTestAccess::angleLockedGesture (rig.ed);
        up (rig.ed, raw, anchor, shift);
        check (! lockedDuringDrag && ! SelfTestAccess::angleLockedGesture (rig.ed),
               "D7 the Stamp tool's Shift lock does not set the gesture's angle flag");
        check (rig.page.arcs.size() == 3,
               "D7 the Stamp drag adds its copies",
               juce::String ((int) rig.page.arcs.size()) + " arcs");
        const auto& copy = rig.page.arcs.back().points;
        check (! copy.empty()
               && std::abs (copy.front().t - expectedT) < 1e-3
               && std::abs (copy.front().t - 2.5) > 0.03
               && std::abs (copy.front().freq - 220.0) < 1.0,
               "D7 the Shift Stamp path stays on the constrained 0/45/90 line from the press",
               juce::String (copy.front().t, 4) + " s");
    }

    // --- the editor: the Measure tool snaps its two points ----------------
    {
        Rig rig;
        rig.addArc (1, { { 2.0, 440.0, 1.0f } }, 0);
        rig.page.guides.push_back ({ true, 5.0 });
        rig.ed.setSnapToGeometry (true);
        rig.ed.setTool (ScoreEditor::Measure);

        const auto pA = screenAt (rig.ed, 2.03, 442.0);
        const auto pB = screenAt (rig.ed, 5.02, 1000.0);
        down (rig.ed, pA);
        check (SelfTestAccess::measureSnapA (rig.ed) == gs::Kind::arcEndpoint
               && (SelfTestAccess::measureA (rig.ed) - screenAt (rig.ed, 2.0, 440.0)).getDistanceFromOrigin() < 0.01f
               && SelfTestAccess::snapMarkerShown (rig.ed),
               "D7 the Measure press snaps its first point to the arc endpoint");
        drag (rig.ed, pB, pA);
        up (rig.ed, pB, pA);
        check (SelfTestAccess::measureSnapB (rig.ed) == gs::Kind::guide
               && std::abs ((double) SelfTestAccess::measureB (rig.ed).x - (double) rig.ed.timeToX (5.0)) < 0.01
               && std::abs ((double) SelfTestAccess::measureB (rig.ed).y - (double) rig.ed.freqToY (1000.0)) < 0.01,
               "D7 the Measure drag snaps its second point to the guide line");

        const auto ro = SelfTestAccess::measureReadout (rig.ed);
        check (ro.snappedTarget == "arc endpoint + guide",
               "D7 the Measure readout names both snapped targets",
               juce::String (ro.snappedTarget));
        const auto txt = SelfTestAccess::measureText (rig.ed);
        check (txt.contains (" | snap: arc endpoint + guide"),
               "D7 the Measure label carries the snap suffix", txt);
        check (SelfTestAccess::snapMarkerShown (rig.ed)
               && SelfTestAccess::snapMarkerLabel (rig.ed) == "guide"
               && (SelfTestAccess::snapMarkerPos (rig.ed) - SelfTestAccess::measureB (rig.ed)).getDistanceFromOrigin() < 0.01f,
               "D7 the Measure snap marker prefers the second snapped point");
        check (rig.steps == 0 && rig.editsStarted == 0 && rig.editsEnded == 0
               && rig.page.arcs.size() == 1 && rig.page.guides.size() == 1
               && rig.ed.getSelectedArc() == -1,
               "D7 geometry snapping the Measure stays view-only");

        const bool consumed = key (rig.ed, juce::KeyPress::escapeKey);
        check (consumed && ! SelfTestAccess::measureShown (rig.ed)
               && SelfTestAccess::measureSnapA (rig.ed) == gs::Kind::none
               && SelfTestAccess::measureSnapB (rig.ed) == gs::Kind::none
               && ! SelfTestAccess::snapMarkerShown (rig.ed),
               "D7 Esc clears the Measure overlay, its snap kinds and its marker");

        Rig ms;
        ms.addArc (1, { { 2.0, 440.0, 1.0f } }, 0);
        ms.ed.setSnapToGeometry (true);
        ms.ed.setTool (ScoreEditor::Measure);
        const auto shift = juce::ModifierKeys (juce::ModifierKeys::shiftModifier);
        const auto qA = screenAt (ms.ed, 1.0, 440.0);
        const auto qB = screenAt (ms.ed, 2.05, 500.0);
        down (ms.ed, qA);
        drag (ms.ed, qB, qA, shift);
        up (ms.ed, qB, qA, shift);
        const auto b = SelfTestAccess::measureB (ms.ed);
        check (SelfTestAccess::measureSnapA (ms.ed) == gs::Kind::none
               && SelfTestAccess::measureSnapB (ms.ed) == gs::Kind::arcEndpoint
               && std::abs ((double) b.y - (double) SelfTestAccess::measureA (ms.ed).y) < 0.01
               && std::abs ((double) b.x - (double) ms.ed.timeToX (2.0)) < 0.01,
               "D7 Shift's Measure axis lock stays exact while the endpoint snaps to the target");
    }

    // --- the shell: the guide commands, undo and the snapshot --------------
    {
        auto mcHolder = std::make_unique<MainComponent> (true);
        auto& mc = *mcHolder;
        mc.setSize (1280, 800);

        const auto& pg0 = HostTestAccess::page (mc);
        const double dur = pg0.durationSec;
        const double pitchLo = pg0.pitchLo;
        const double pitchHi = pg0.pitchHi;
        check (pg0.guides.empty(),
               "D7 the page starts with no guides");

        const int undo0 = mc.undoDepth();
        const int pub0 = mc.modelSnapshotPublishCount();
        const auto rev0 = SelfTestAccess::document (mc).revision();

        HostTestAccess::seekPlayhead (mc, 3.25);
        SelfTestAccess::addGuideAtPlayhead (mc, true);
        const auto& g1 = HostTestAccess::page (mc).guides;
        check (g1.size() == 1 && g1[0].vertical && closeD (g1[0].value, 3.25),
               "D7 Add vertical guide at playhead stores the playhead's time",
               juce::String ((int) g1.size()) + " guide(s)");
        check (SelfTestAccess::flashMessage (mc) == "Vertical guide added at the playhead",
               "D7 the vertical guide command flashes its confirmation",
               SelfTestAccess::flashMessage (mc));
        check (mc.undoDepth() == undo0 + 1
               && SelfTestAccess::document (mc).revision() == rev0 + 1
               && mc.modelSnapshotPublishCount() == pub0 + 1,
               "D7 adding a guide is one transaction, one undo step and one publication");

        {
            auto& pub = SelfTestAccess::snapshotPublisher (mc);
            auto* snap = pub.take();
            const int pi = SelfTestAccess::currentPage (mc);
            check (snap != nullptr && pi >= 0 && pi < (int) snap->pages.size()
                   && snap->pages[(size_t) pi].guides.size() == 1
                   && snap->pages[(size_t) pi].guides[0].vertical
                   && closeD (snap->pages[(size_t) pi].guides[0].value, 3.25),
                   "D7 the published snapshot carries the guide by value");
            pub.retireReader();
            pub.clear();
        }

        mc.undo();
        check (HostTestAccess::page (mc).guides.empty() && mc.undoDepth() == undo0,
               "D7 undoing the guide command removes the guide");

        HostTestAccess::seekPlayhead (mc, 3.25);
        int selId = -1;
        double selFreq = 0.0;
        for (const auto& a : HostTestAccess::page (mc).arcs)
            if (! a.points.empty())
            {
                selId = a.id;
                selFreq = a.freqAt (3.25);
                break;
            }
        check (selId >= 0, "D7 the demo page has an arc to select");
        SelfTestAccess::selectArcs (mc, { selId });
        const int undoH = mc.undoDepth();
        const int pubH = mc.modelSnapshotPublishCount();
        SelfTestAccess::addGuideAtPlayhead (mc, false);
        const auto& gh = HostTestAccess::page (mc).guides;
        check (gh.size() == 1 && ! gh[0].vertical
               && closeD (gh[0].value, std::clamp (selFreq, pitchLo, pitchHi), 1e-6),
               "D7 Add horizontal guide at playhead takes the selected arc's pitch at the playhead",
               juce::String (gh[0].value, 3) + " Hz");
        check (SelfTestAccess::flashMessage (mc) == "Horizontal guide added at the playhead",
               "D7 the horizontal guide command flashes its confirmation",
               SelfTestAccess::flashMessage (mc));
        check (mc.undoDepth() == undoH + 1 && mc.modelSnapshotPublishCount() == pubH + 1,
               "D7 adding a horizontal guide is one undo step and one publication");

        SelfTestAccess::selectArcs (mc, {});
        HostTestAccess::seekPlayhead (mc, 2.0);
        SelfTestAccess::addGuideAtPlayhead (mc, false);
        const auto& gf = HostTestAccess::page (mc).guides;
        const double centre = std::clamp (
            std::sqrt (std::max (1.0, pitchLo) * std::max (1.0, pitchHi)), pitchLo, pitchHi);
        check (gf.size() == 2 && closeD (gf[1].value, centre, 1e-6),
               "D7 with no selection a horizontal guide sits at the page's pitch centre",
               juce::String (gf.back().value, 3) + " Hz");

        HostTestAccess::seekPlayhead (mc, -5.0);
        SelfTestAccess::addGuideAtPlayhead (mc, true);
        check (closeD (HostTestAccess::page (mc).guides.back().value, 0.0),
               "D7 a vertical guide clamps a playhead before the page to 0");

        HostTestAccess::seekPlayhead (mc, dur + 10.0);
        SelfTestAccess::addGuideAtPlayhead (mc, true);
        check (closeD (HostTestAccess::page (mc).guides.back().value, dur),
               "D7 a vertical guide clamps a playhead past the page to the page end");

        HostTestAccess::seekPlayhead (mc, std::numeric_limits<double>::quiet_NaN());
        SelfTestAccess::addGuideAtPlayhead (mc, true);
        check (closeD (HostTestAccess::page (mc).guides.back().value, 0.0),
               "D7 a non-finite playhead places a vertical guide at 0");
        HostTestAccess::seekPlayhead (mc, 0.0);

        const int undoR = mc.undoDepth();
        const int pubR = mc.modelSnapshotPublishCount();
        SelfTestAccess::removeAllGuides (mc);
        check (HostTestAccess::page (mc).guides.empty()
               && mc.undoDepth() == undoR + 1
               && mc.modelSnapshotPublishCount() == pubR + 1,
               "D7 Remove all guides is one undo step and one publication");
        SelfTestAccess::removeAllGuides (mc);
        check (mc.undoDepth() == undoR + 1 && mc.modelSnapshotPublishCount() == pubR + 1,
               "D7 Remove all guides on a page with no guides is a no-op");
        mc.undo();
        check (HostTestAccess::page (mc).guides.size() == 5,
               "D7 undoing Remove all guides brings every guide back",
               juce::String ((int) HostTestAccess::page (mc).guides.size()) + " guide(s)");
    }

    // --- the shell: the page's guide limit ---------------------------------
    {
        auto mcHolder = std::make_unique<MainComponent> (true);
        auto& mc = *mcHolder;
        mc.setSize (1280, 800);

        juce::var piece = mc.pieceToVar();
        bool shaped = false;
        if (auto* root = piece.getDynamicObject())
        {
            auto pagesVar = root->getProperty ("pages");
            if (auto* arr = pagesVar.getArray(); arr != nullptr && ! arr->isEmpty())
            {
                auto pageVar = arr->getReference (0);
                if (auto* pgObj = pageVar.getDynamicObject())
                {
                    juce::Array<juce::var> gs;
                    for (int i = 0; i < upic::limits::kMaxGuidesPerPage; ++i)
                    {
                        auto* g = new juce::DynamicObject();
                        g->setProperty ("vertical", (i % 2) == 0);
                        g->setProperty ("value", (i % 2) == 0 ? 1.0 : 440.0);
                        gs.add (juce::var (g));
                    }
                    pgObj->setProperty ("guides", gs);
                    shaped = true;
                }
            }
        }
        check (shaped && mc.loadFromVar (piece),
               "D7 a piece carrying the guide limit loads");
        check ((int) HostTestAccess::page (mc).guides.size() == upic::limits::kMaxGuidesPerPage,
               "D7 the page holds the full guide limit",
               juce::String ((int) HostTestAccess::page (mc).guides.size()));

        const int undo0 = mc.undoDepth();
        const int pub0 = mc.modelSnapshotPublishCount();
        SelfTestAccess::addGuideAtPlayhead (mc, true);
        check ((int) HostTestAccess::page (mc).guides.size() == upic::limits::kMaxGuidesPerPage
               && mc.undoDepth() == undo0 && mc.modelSnapshotPublishCount() == pub0,
               "D7 a page at the guide limit refuses another guide without an undo step");
        check (SelfTestAccess::flashMessage (mc) == "This page already holds 256 guides (the limit)",
               "D7 the guide limit refusal names the limit",
               SelfTestAccess::flashMessage (mc));
    }
}
