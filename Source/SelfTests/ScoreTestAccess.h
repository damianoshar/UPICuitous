#pragma once
#include "../ScoreEditor.h"
#include "../ExactValue.h"

// Canvas tests can exercise hit testing and gestures without constructing or
// including the application, the plug-in session or the audio device.
struct ScoreTestAccess
{
    // --- the score canvas --------------------------------------------------
    static juce::Rectangle<float> timeStripHitRect (const ScoreEditor& ed)
    {
        return ed.timeStripHitRect();
    }

    static juce::Rectangle<float> zoneRect (const ScoreEditor& ed, int id)
    {
        if (ed.page == nullptr) return {};
        for (auto& z : ed.page->zones) if (z.id == id) return ed.zoneRect (z);
        return {};
    }

    static double zoneTime (const ScoreEditor& ed, int id, int which)
    {
        if (ed.page == nullptr) return -1.0;
        for (auto& z : ed.page->zones)
            if (z.id == id) return which == 0 ? z.t0 : z.t1;
        return -1.0;
    }

    static void beginZoneDrag (ScoreEditor& ed, juce::Point<float> pos)
    {
        ed.beginZoneDrag (pos);
    }

    static void dragZoneTo (ScoreEditor& ed, juce::Point<float> pos)
    {
        ed.dragZoneTo (pos);
    }

    static bool commitLine (ScoreEditor& ed, juce::Point<float> p0, juce::Point<float> p1)
    {
        return ed.commitLine (p0, p1);
    }

    // D3: the Cut tool's model commands, driven directly for the refusal and
    // invariant checks; the suite also drives the tool with pointer events.
    static bool setSelectedInterpolation (ScoreEditor& ed, int mode)
    {
        return ed.setSelectedInterpolation (mode);
    }

    static bool beautify (ScoreEditor& ed, int command,
                          const std::map<int, std::pair<int, int>>* ranges = nullptr)
    {
        return ed.applyBeautify (command, ranges);
    }

    static bool generateHarmonics (ScoreEditor& ed, int highest, bool fundamental, const juce::String& name)
    {
        return ed.generateHarmonics (highest, fundamental, name);
    }

    static void arrayArcs (ScoreEditor& ed, int count, double seconds, double semitones)
    {
        ed.arrayArcs (count, seconds, semitones);
    }

    static bool splitArcAt (ScoreEditor& ed, int id, double t)
    {
        return ed.splitArcAt (id, t);
    }

    static bool trimArc (ScoreEditor& ed, int id, double t0, double t1)
    {
        return ed.trimArc (id, t0, t1);
    }

    static bool joinArcs (ScoreEditor& ed, int idA, int idB)
    {
        return ed.joinArcs (idA, idB);
    }

    static int cutPreviewArc (const ScoreEditor& ed)       { return ed.cutArcId; }
    static bool cutPreviewDragging (const ScoreEditor& ed) { return ed.cutDragging; }
    static bool cutPreviewJoinFrom (const ScoreEditor& ed) { return ed.cutHasJoinFrom; }
    static bool cutPreviewJoinTo (const ScoreEditor& ed)   { return ed.cutHasJoinTo; }

    // D4: the symmetry and harmonic brush preview and labels, driven the way
    // the renderer drives them (no model change).
    static int symmetryGhostCount (ScoreEditor& ed)
    {
        ed.buildSymmetryPreview();
        return (int) ed.symmetryGhostPts.size();
    }

    static std::vector<std::vector<juce::Point<float>>> symmetryGhosts (ScoreEditor& ed)
    {
        ed.buildSymmetryPreview();
        return ed.symmetryGhostPts;
    }

    static bool symmetryAxesShown (ScoreEditor& ed, bool& timeAxis, bool& pitchAxis)
    {
        ed.buildSymmetryPreview();
        timeAxis = ed.symmetryShowTimeAxis;
        pitchAxis = ed.symmetryShowPitchAxis;
        return timeAxis || pitchAxis;
    }

    static juce::String gestureLabel (const ScoreEditor& ed, const juce::String& base)
    {
        return ed.gestureLabel (base);
    }

    // D5: the stamp and repeat brush - the picker, the last-touched arc and
    // the preview outline (built the way the renderer builds it).
    static int stampArcId (const ScoreEditor& ed) { return ed.pickStampArcId(); }
    static int lastTouchedArcId (const ScoreEditor& ed) { return ed.lastTouchedArcId; }
    static bool stampPreviewShown (const ScoreEditor& ed) { return ed.stampPreviewShown; }
    static juce::String toolName (const ScoreEditor& ed) { return ed.toolName(); }

    static std::vector<juce::Point<float>> stampPreviewPoints (ScoreEditor& ed)
    {
        ed.buildStampPreview();
        return ed.stampPreviewPts;
    }

    // D6: the Measure tool's transient overlay and readout.
    static bool measureShown (const ScoreEditor& ed)       { return ed.measureShown; }
    static bool measureDragging (const ScoreEditor& ed)    { return ed.measureDragging; }
    static juce::Point<float> measureA (const ScoreEditor& ed) { return ed.measureA; }
    static juce::Point<float> measureB (const ScoreEditor& ed) { return ed.measureB; }
    static upic::measure::Readout measureReadout (const ScoreEditor& ed)
    {
        return ed.measureReadout();
    }
    static juce::String measureText (const ScoreEditor& ed) { return ed.measureReadoutText(); }

    // D7: geometry magnets, angle lock and guide layers.
    static bool snapToGeometryState (const ScoreEditor& ed) { return ed.snapToGeometry; }
    static bool snapMarkerShown (const ScoreEditor& ed)     { return ed.snapMarkerShown; }
    static juce::Point<float> snapMarkerPos (const ScoreEditor& ed) { return ed.snapMarkerPos; }
    static juce::String snapMarkerLabel (const ScoreEditor& ed)     { return ed.snapMarkerLabel; }
    static upic::geom_snap::Kind measureSnapA (const ScoreEditor& ed) { return ed.measureSnapA; }
    static upic::geom_snap::Kind measureSnapB (const ScoreEditor& ed) { return ed.measureSnapB; }
    static bool angleLockedGesture (const ScoreEditor& ed) { return ed.angleLockedGesture; }
    static int geometryTargetCount (const ScoreEditor& ed)
    {
        std::vector<upic::geom_snap::Target> targets;
        ed.buildGeometryTargets (targets);
        return (int) targets.size();
    }
    static std::vector<upic::geom_snap::Target> geometryTargets (const ScoreEditor& ed)
    {
        std::vector<upic::geom_snap::Target> targets;
        ed.buildGeometryTargets (targets);
        return targets;
    }
    static upic::geom_snap::Scale geometrySnapScale (const ScoreEditor& ed)
    {
        return ed.geometrySnapScale();
    }
    static bool geometrySnapPoint (const ScoreEditor& ed, double& t, double& f,
                                   upic::geom_snap::Kind* kind = nullptr)
    {
        upic::geom_snap::Result r;
        const bool hit = ed.geometrySnapPoint (t, f, &r);
        if (kind != nullptr) *kind = hit ? r.target.kind : upic::geom_snap::Kind::none;
        return hit;
    }
    static void quantizeXY (const ScoreEditor& ed, double& t, double& f, bool allowGeometry)
    {
        ed.quantizeXY (t, f, allowGeometry);
    }
    static juce::Point<float> snapMeasurePoint (const ScoreEditor& ed, juce::Point<float> p,
                                                upic::geom_snap::Kind* kind = nullptr)
    {
        upic::geom_snap::Kind k = upic::geom_snap::Kind::none;
        const auto out = ed.snapMeasurePoint (p, k);
        if (kind != nullptr) *kind = k;
        return out;
    }

    static bool commitStroke (ScoreEditor& ed, const std::vector<juce::Point<float>>& points)
    {
        ed.strokePts.clear();
        for (const auto& point : points)
            ed.strokePts.push_back ({ point, 1.0f });
        const bool added = ed.commitStroke();
        ed.strokePts.clear();
        return added;
    }

    static bool lastArcPointsSorted (const ScoreEditor& ed)
    {
        if (ed.page == nullptr || ed.page->arcs.empty()) return false;
        const auto& pts = ed.page->arcs.back().points;
        for (size_t i = 1; i < pts.size(); ++i)
            if (pts[i].t < pts[i - 1].t) return false;
        return true;
    }

    static bool lastArcHasStaircase (const ScoreEditor& ed)
    {
        if (ed.page == nullptr || ed.page->arcs.empty()) return false;
        const auto& pts = ed.page->arcs.back().points;
        for (size_t i = 1; i < pts.size(); ++i)
            if (std::abs (pts[i].t - pts[i - 1].t) < 1e-9
                && std::abs (pts[i].freq - pts[i - 1].freq) > 1e-9)
                return true;
        return false;
    }

    static std::vector<double> lastArcFreqs (const ScoreEditor& ed)
    {
        std::vector<double> f;
        if (ed.page == nullptr || ed.page->arcs.empty()) return f;
        for (auto& p : ed.page->arcs.back().points) f.push_back (p.freq);
        return f;
    }

    static int lastArcPointCount (const ScoreEditor& ed)
    {
        if (ed.page == nullptr || ed.page->arcs.empty()) return 0;
        return (int) ed.page->arcs.back().points.size();
    }

    static void applyZoneMenu (ScoreEditor& ed, int id, int action)
    {
        ed.applyZoneMenu (id, action);
    }

    static juce::String remaindersText (const std::vector<int>& r)
    {
        return ScoreEditor::remaindersText (r);
    }

    static int zoneSieveM (const ScoreEditor& ed, int id)
    {
        if (ed.page == nullptr) return -1;
        for (auto& z : ed.page->zones) if (z.id == id) return z.m;
        return -1;
    }

    static std::vector<int> zoneSieveR (const ScoreEditor& ed, int id)
    {
        if (ed.page == nullptr) return {};
        for (auto& z : ed.page->zones) if (z.id == id) return z.remainders;
        return {};
    }

    static double zoneTimeGrid (const ScoreEditor& ed, int id)
    {
        if (ed.page == nullptr) return -1.0;
        for (auto& z : ed.page->zones) if (z.id == id) return z.timeGrid;
        return -1.0;
    }

    static double zoneStickiness (const ScoreEditor& ed, int id)
    {
        if (ed.page == nullptr) return -2.0;
        for (auto& z : ed.page->zones) if (z.id == id) return z.stickiness;
        return -2.0;
    }

    static std::vector<int> arcsNear (const ScoreEditor& ed, juce::Point<float> pos, float maxD = -1.0f)
    {
        return ed.hitTester().arcsNear (pos, maxD);
    }

    static int pickArc (const ScoreEditor& ed, juce::Point<float> pos)
    {
        return ed.hitTester().pickArc (pos);
    }

    // U9b: the arc whose endpoint is under pos, or -1. The endpoint index and
    // distance are not part of the contract the rows ask about.
    static int pickArcEndpoint (const ScoreEditor& ed, juce::Point<float> pos,
                                float maxD = -1.0f)
    {
        return ed.hitTester().pickArcEndpoint (pos, maxD).arcId;
    }

    // U9b: the point the dot-grab finds, as "arc:index", or empty.
    static juce::String pickPointRef (const ScoreEditor& ed, juce::Point<float> pos)
    {
        const auto ref = ed.hitTester().pickPoint (pos);
        return ref ? juce::String (ref->arcId) + ":" + juce::String (ref->index) : juce::String();
    }

    // U9b: the arc the Cut tool is holding, without the click that would cut it.
    // The highlight is the canvas's second drawing of an arc and only shows while
    // the tool has one; -1 takes the mark off the page.
    static void setCutArc (ScoreEditor& ed, int arcId)
    {
        ed.cutArcId = arcId;
    }

    static int pickZone (const ScoreEditor& ed, juce::Point<float> pos)
    {
        return ed.hitTester().pickZone (pos);
    }

    static int zoneHandleAt (const ScoreEditor& ed, int zoneId, juce::Point<float> pos)
    {
        if (ed.page == nullptr) return 0;
        for (const auto& z : ed.page->zones)
            if (z.id == zoneId) return ed.hitTester().zoneHandleAt (z, pos);
        return 0;
    }
};
