#include <JuceHeader.h>
#include "SelfTest.h"
#include "SelfTestAccess.h"
#include "../ScoreEditor.h"
#include "../CommandDispatcher.h"

#include <algorithm>
#include <cmath>
#include <vector>

//==============================================================================
// D3: Cut, trim and join.
//
// The Cut tool edits existing arcs at the pointer: a click splits an arc at the
// pointer's time, a drag across an arc trims or erases the covered span, and a
// drag from one arc's endpoint to another arc's endpoint joins them. The arc
// menu also joins two selected arcs. The suite drives both the tool with
// pointer events and the model commands directly (for the refusal paths), and
// pins that every mutation is one labelled undo step that undoes cleanly.

namespace
{
    bool closeD (double a, double b, double tol = 1e-9)
    {
        return std::abs (a - b) <= tol * juce::jmax (1.0, juce::jmax (std::abs (a), std::abs (b)));
    }

    bool samePoints (const std::vector<upic::ArcPoint>& a, const std::vector<upic::ArcPoint>& b)
    {
        if (a.size() != b.size()) return false;
        for (size_t i = 0; i < a.size(); ++i)
            if (! closeD (a[i].t, b[i].t) || ! closeD (a[i].freq, b[i].freq)
                || ! closeD (a[i].i, b[i].i, 1e-6))
                return false;
        return true;
    }

    bool sortedPoints (const std::vector<upic::ArcPoint>& pts)
    {
        for (size_t i = 1; i < pts.size(); ++i)
            if (pts[i].t < pts[i - 1].t) return false;
        return true;
    }

    // Every field except the id and the points: split and join copy the arc.
    bool sameArcFields (const upic::Arc& x, const upic::Arc& y)
    {
        return x.waveformId == y.waveformId && x.envelopeId == y.envelopeId
            && closeD (x.intensity, y.intensity) && x.muted == y.muted
            && x.mode == y.mode && x.sampleId == y.sampleId && closeD (x.refFreq, y.refFreq)
            && x.pitchMode == y.pitchMode && x.reversed == y.reversed
            && x.waveUse == y.waveUse && closeD (x.modRate, y.modRate)
            && closeD (x.modDepth, y.modDepth)
            && closeD (x.pmRatio, y.pmRatio) && closeD (x.pmIndex, y.pmIndex)
            && x.pmIndexEnv == y.pmIndexEnv && closeD (x.pmFeedback, y.pmFeedback)
            && x.pmOps == y.pmOps && closeD (x.pmR2, y.pmR2) && closeD (x.pmR3, y.pmR3)
            && closeD (x.pmR4, y.pmR4) && closeD (x.pmI2, y.pmI2) && closeD (x.pmI3, y.pmI3)
            && closeD (x.pmI4, y.pmI4) && x.stepDivisions == y.stepDivisions
            && x.amplitudeTableId == y.amplitudeTableId
            && x.modulatorArcId == y.modulatorArcId && x.modTarget == y.modTarget
            && closeD (x.modArcDepth, y.modArcDepth) && x.modAlign == y.modAlign
            && x.channelId == y.channelId && x.space == y.space
            && x.hasGuerrero == y.hasGuerrero;
    }

    struct Rig
    {
        std::vector<upic::Waveform> waves;
        upic::Page page;
        double playhead = 0.0;
        juce::CriticalSection lock;
        ScoreEditor ed;

        // The app's transaction, watched the way the gesture suite watches it.
        upic::CommandDispatcher dispatcher;
        int steps = 0;
        juce::String lastStepLabel;
        juce::String lastNotice;
        std::vector<upic::PieceModel> undoModels;

        Rig()
        {
            waves.emplace_back (7, "Red", juce::Colours::red);
            page.durationSec = 8.0;

            ed.setModelLock (&lock);
            ed.bind (&page, &waves, &playhead, [this]{ dispatcher.reportChange (true); });
            ed.setSize (800, 400);

            ed.onNotice = [this] (const juce::String& what) { lastNotice = what; };

            dispatcher.install (
                [this]
                {
                    auto m = std::make_unique<upic::PieceModel>();
                    m->pages.push_back (page);
                    m->currentPage = 0;
                    return m;
                },
                [this] (upic::PieceModel&& model, const juce::String& label)
                {
                    ++steps;
                    lastStepLabel = label;
                    undoModels.push_back (std::move (model));
                },
                [this] (bool) {},
                [this] {});

            ed.onEditStart = [this] (const juce::String& what) { dispatcher.beginCommand (what); };
            ed.onEditEnd = [this] { dispatcher.endCommand(); };
            ed.onEditCancel = [this] { dispatcher.cancelCommand(); };
        }

        int addArc (int id, std::vector<upic::ArcPoint> pts, int mode = 0)
        {
            upic::Arc a;
            a.id = id;
            a.mode = mode;
            a.waveformId = 7;
            a.points = std::move (pts);
            page.arcs.push_back (a);
            if (id >= page.nextArcId) page.nextArcId = id + 1;
            return id;
        }

        upic::Arc* arc (int id)
        {
            for (auto& a : page.arcs) if (a.id == id) return &a;
            return nullptr;
        }

        void undoLast()
        {
            if (undoModels.empty()) return;
            const auto model = undoModels.back();
            undoModels.pop_back();
            if (! model.pages.empty()) page = model.pages.front();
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

    juce::Point<float> screenAt (const Rig& rig, double t, double f)
    {
        return { rig.ed.timeToX (t), rig.ed.freqToY (f) };
    }
}

void upic::runCutJoinChecks (SelfTest& t)
{
    auto check = [&t] (bool ok, const juce::String& name, const juce::String& detail = {})
    {
        t.check (ok, name, detail);
    };

    // --- the hit test agrees with the mapper --------------------------------
    {
        Rig rig;
        rig.addArc (1, { { 1.0, 220.0, 1.0f }, { 2.0, 330.0, 1.0f }, { 4.0, 440.0, 1.0f },
                         { 6.0, 660.0, 1.0f }, { 7.0, 880.0, 1.0f } });
        const auto* a = rig.arc (1);
        const double testT = 3.0;
        const auto p = screenAt (rig, testT, a->freqAt (testT));
        const auto hit = rig.ed.hitTester().pickArcTime (p);
        check (hit.arcId == 1,
               "D3 pickArcTime finds the arc under the pointer",
               juce::String (hit.arcId));
        check (closeD (hit.time, rig.ed.xToTime (p.x)) && std::abs (hit.time - testT) < 0.05,
               "D3 the split time is the mapper's time under the pointer",
               juce::String (hit.time, 4) + " vs " + juce::String (testT, 4));

        const auto ep0 = rig.ed.hitTester().pickArcEndpoint (screenAt (rig, 1.0, 220.0));
        const auto ep1 = rig.ed.hitTester().pickArcEndpoint (screenAt (rig, 7.0, 880.0));
        check (ep0.arcId == 1 && ep0.endpoint == 0 && ep1.arcId == 1 && ep1.endpoint == 1,
               "D3 pickArcEndpoint names the arc and which end is under the pointer",
               juce::String (ep0.arcId) + "/" + juce::String (ep0.endpoint) + " and "
                   + juce::String (ep1.arcId) + "/" + juce::String (ep1.endpoint));
        check (rig.ed.hitTester().pickArcEndpoint (screenAt (rig, 4.0, 1200.0)).arcId == -1,
               "D3 pickArcEndpoint finds nothing away from the endpoints");
    }

    // --- a click splits at the pointer's time --------------------------------
    {
        Rig rig;
        upic::Arc original;
        original.id = 1;
        original.waveformId = 7; original.envelopeId = 3;
        original.intensity = 0.42f; original.muted = true;
        original.mode = 0; original.sampleId = 5; original.refFreq = 330.0;
        original.pitchMode = 1; original.reversed = true;
        original.waveUse = 2; original.modRate = 1.3; original.modDepth = 0.4;
        original.pmRatio = 3.1; original.pmIndex = 2.2; original.pmIndexEnv = 1;
        original.pmFeedback = 0.25; original.pmOps = 4;
        original.pmR2 = 1.1; original.pmR3 = 4.4; original.pmR4 = 6.6;
        original.pmI2 = 0.3; original.pmI3 = 0.8; original.pmI4 = 1.2;
        original.stepDivisions = 12; original.amplitudeTableId = 8;
        original.modulatorArcId = 99; original.modTarget = 1; original.modArcDepth = 0.7;
        original.modAlign = 1; original.channelId = 2; original.space = 3;
        original.points = { { 1.0, 220.0, 0.5f }, { 2.0, 330.0, 0.8f }, { 4.0, 440.0, 1.0f },
                            { 6.0, 660.0, 0.6f }, { 7.0, 880.0, 0.9f } };
        rig.page.arcs.push_back (original);
        rig.page.nextArcId = 2;
        rig.ed.setTool (ScoreEditor::Cut);

        const double cutT = 3.0;
        const double cutF = original.freqAt (cutT);
        const auto p = screenAt (rig, cutT, cutF);
        down (rig, p);
        check (rig.steps == 0 && rig.page.arcs.size() == 1
               && ! rig.dispatcher.isCommandOpen()
               && SelfTestAccess::cutPreviewArc (rig.ed) == 1,
               "D3 a Cut press previews the hit arc and opens no transaction");
        up (rig, p, p);

        check (rig.page.arcs.size() == 2 && rig.steps == 1
               && rig.lastStepLabel == "Cut the arc"
               && ! rig.dispatcher.isCommandOpen(),
               "D3 a click splits the arc in one labelled undo step",
               juce::String ((int) rig.page.arcs.size()) + " arcs, "
                   + juce::String (rig.steps) + " steps, " + rig.lastStepLabel);

        auto* left = rig.arc (1);
        upic::Arc* right = nullptr;
        for (auto& a : rig.page.arcs) if (a.id != 1) right = &a;
        check (left != nullptr && right != nullptr && right->id == 2
               && rig.page.nextArcId == 3,
               "D3 the right side gets a new id from nextArcId",
               right != nullptr ? juce::String (right->id) : juce::String ("none"));

        if (left != nullptr && right != nullptr)
        {
            check (sameArcFields (*left, original) && sameArcFields (*right, original),
                   "D3 both sides carry every other field of the arc");
            check (sortedPoints (left->points) && sortedPoints (right->points)
                   && closeD (left->startTime(), 1.0) && closeD (left->endTime(), cutT)
                   && closeD (right->startTime(), cutT) && closeD (right->endTime(), 7.0),
                   "D3 the two sides meet at the cut time",
                   juce::String (left->startTime(), 3) + ".." + juce::String (left->endTime(), 3)
                       + " | " + juce::String (right->startTime(), 3) + ".."
                       + juce::String (right->endTime(), 3));
            check (left->points.size() >= 2 && right->points.size() >= 2
                   && closeD (left->points.back().freq, cutF, 1e-6)
                   && closeD (right->points.front().freq, cutF, 1e-6)
                   && closeD (left->points.back().i, original.intensityAt (cutT), 1e-5)
                   && closeD (right->points.front().i, original.intensityAt (cutT), 1e-5),
                   "D3 the cut point is log-interpolated in pitch and linear in intensity",
                   juce::String (left->points.back().freq, 3) + " vs " + juce::String (cutF, 3));

            bool unionOk = true;
            for (double sample : { 1.0, 1.5, 2.0, 2.7, 3.0, 3.3, 4.0, 5.0, 6.2, 7.0 })
            {
                const double want = original.freqAt (sample);
                const double got = sample <= cutT ? left->freqAt (sample) : right->freqAt (sample);
                if (! closeD (got, want, 1e-6)) unionOk = false;
            }
            check (unionOk, "D3 the two sides' union reproduces the original curve");
        }

        rig.undoLast();
        check (rig.page.arcs.size() == 1 && rig.arc (1) != nullptr
               && sameArcFields (*rig.arc (1), original)
               && samePoints (rig.arc (1)->points, original.points)
               && rig.page.nextArcId == 2,
               "D3 undoing the split restores the single arc exactly");
    }

    // --- refusals: an end, a one-point arc, another layer, the arc cap ------
    {
        Rig rig;
        rig.addArc (1, { { 1.0, 220.0, 1.0f }, { 2.0, 330.0, 1.0f }, { 3.0, 440.0, 1.0f } });
        rig.addArc (2, { { 2.0, 330.0, 1.0f } });
        rig.addArc (3, { { 1.0, 220.0, 1.0f }, { 3.0, 440.0, 1.0f } }, 1);
        rig.ed.setLayer (0);

        check (! SelfTestAccess::splitArcAt (rig.ed, 1, 1.0001)
               && rig.lastNotice.contains ("too close"),
               "D3 splitting within the minimum spacing of an end refuses with a notice",
               rig.lastNotice);
        rig.lastNotice.clear();
        check (! SelfTestAccess::splitArcAt (rig.ed, 1, 2.9999)
               && rig.lastNotice.isNotEmpty(),
               "D3 splitting at the far end refuses with a notice", rig.lastNotice);
        rig.lastNotice.clear();
        check (! SelfTestAccess::splitArcAt (rig.ed, 2, 2.0)
               && rig.lastNotice.contains ("one-point"),
               "D3 splitting a one-point arc refuses with a notice", rig.lastNotice);
        rig.lastNotice.clear();
        check (! SelfTestAccess::splitArcAt (rig.ed, 3, 2.0)
               && rig.lastNotice.contains ("current layer"),
               "D3 splitting an arc on another layer refuses with a notice", rig.lastNotice);
        rig.lastNotice.clear();
        check (! SelfTestAccess::trimArc (rig.ed, 3, 1.5, 2.5)
               && rig.lastNotice.isNotEmpty(),
               "D3 trimming an arc on another layer refuses with a notice", rig.lastNotice);
        rig.lastNotice.clear();
        check (! SelfTestAccess::trimArc (rig.ed, 1, 5.0, 6.0)
               && rig.lastNotice.isNotEmpty(),
               "D3 a trim outside the arc's span refuses with a notice", rig.lastNotice);
        check (rig.page.arcs.size() == 3 && rig.steps == 0
               && ! rig.dispatcher.isCommandOpen(),
               "D3 refused cut commands change nothing and leave no transaction",
               juce::String (rig.steps) + " steps");

        // The pointer paths of the same refusals.
        rig.lastNotice.clear();
        rig.ed.setTool (ScoreEditor::Cut);
        const auto pe = screenAt (rig, 3.0, 440.0);
        down (rig, pe);
        up (rig, pe, pe);
        check (rig.page.arcs.size() == 3 && rig.steps == 0
               && ! rig.dispatcher.isCommandOpen() && rig.lastNotice.isNotEmpty(),
               "D3 clicking an arc's end with the Cut tool refuses and changes nothing",
               rig.lastNotice);

        rig.lastNotice.clear();
        const auto pOne = screenAt (rig, 2.0, 330.0);
        down (rig, pOne);
        up (rig, pOne, pOne);
        check (rig.page.arcs.size() == 3 && rig.steps == 0
               && ! rig.dispatcher.isCommandOpen() && rig.lastNotice.isNotEmpty(),
               "D3 clicking a one-point arc with the Cut tool refuses and changes nothing",
               rig.lastNotice);
    }

    // --- the page's arc cap refuses a split and an interior trim ------------
    {
        Rig rig;
        upic::Arc target;
        target.id = 1;
        target.mode = 0;
        target.points = { { 1.0, 220.0, 1.0f }, { 3.0, 440.0, 1.0f }, { 5.0, 880.0, 1.0f } };
        rig.page.arcs.push_back (target);
        upic::Arc filler;
        filler.id = 2;
        filler.mode = 0;
        rig.page.arcs.push_back (filler);
        rig.page.nextArcId = 3;
        while ((int) rig.page.arcs.size() < upic::limits::kMaxArcsPerPage)
            rig.page.arcs.push_back (filler);
        const auto sizeBefore = rig.page.arcs.size();

        check (! SelfTestAccess::splitArcAt (rig.ed, 1, 2.0)
               && rig.lastNotice.contains ("limit")
               && rig.page.arcs.size() == sizeBefore && rig.steps == 0,
               "D3 splitting at the arc limit refuses with a notice and changes nothing",
               rig.lastNotice);
        rig.lastNotice.clear();
        check (! SelfTestAccess::trimArc (rig.ed, 1, 2.0, 4.0)
               && rig.lastNotice.contains ("limit")
               && rig.page.arcs.size() == sizeBefore && rig.steps == 0,
               "D3 a split-producing trim at the arc limit refuses and changes nothing",
               rig.lastNotice);
    }

    // --- a drag across an end shortens the arc, same id ---------------------
    {
        Rig rig;
        const std::vector<upic::ArcPoint> pts = {
            { 1.0, 220.0, 1.0f }, { 2.0, 330.0, 0.7f }, { 3.0, 440.0, 1.0f },
            { 4.0, 660.0, 0.5f }, { 5.0, 880.0, 1.0f } };
        rig.addArc (1, pts);
        rig.ed.setTool (ScoreEditor::Cut);
        const double fromT = 4.5, toT = 6.0;
        const double boundaryF = rig.arc (1)->freqAt (fromT);
        const auto p0 = screenAt (rig, fromT, boundaryF);
        const auto p1 = screenAt (rig, toT, boundaryF);
        down (rig, p0);
        drag (rig, p1, p0);
        check (SelfTestAccess::cutPreviewDragging (rig.ed) && rig.steps == 0
               && rig.page.arcs.size() == 1 && rig.arc (1)->points.size() == pts.size(),
               "D3 dragging the Cut tool previews the span without changing the model",
               juce::String (SelfTestAccess::cutPreviewDragging (rig.ed) ? "dragging" : "not dragging")
                   + ", " + juce::String (rig.steps) + " steps");
        up (rig, p1, p0);
        check (rig.page.arcs.size() == 1 && rig.page.arcs.front().id == 1
               && rig.steps == 1 && rig.lastStepLabel == "Trim the arc",
               "D3 trimming an end keeps the arc's id and is one labelled undo step",
               juce::String ((int) rig.page.arcs.size()) + " arcs, " + juce::String (rig.steps)
                   + " steps, " + rig.lastStepLabel);
        if (rig.arc (1) != nullptr)
        {
            const auto& tp = rig.arc (1)->points;
            check (sortedPoints (tp) && closeD (tp.front().t, 1.0)
                   && closeD (tp.back().t, fromT)
                   && closeD (tp.back().freq, boundaryF, 1e-6)
                   && tp.size() >= 2,
                   "D3 the trimmed end lands on the interpolated boundary point",
                   juce::String (tp.back().t, 3) + " / " + juce::String (tp.back().freq, 3));
        }
        rig.undoLast();
        check (rig.page.arcs.size() == 1 && rig.arc (1) != nullptr
               && samePoints (rig.arc (1)->points, pts),
               "D3 undoing the trim restores the original points");
    }

    // --- a drag across the middle splits into two arcs ----------------------
    {
        Rig rig;
        const std::vector<upic::ArcPoint> pts = {
            { 1.0, 220.0, 1.0f }, { 2.0, 330.0, 1.0f }, { 3.0, 440.0, 1.0f },
            { 4.0, 660.0, 1.0f }, { 5.0, 880.0, 1.0f } };
        rig.addArc (1, pts);
        const upic::Arc original = *rig.arc (1);
        rig.ed.setTool (ScoreEditor::Cut);
        const double fromT = 2.5, toT = 3.5;
        const auto p0 = screenAt (rig, fromT, original.freqAt (fromT));
        const auto p1 = screenAt (rig, toT, original.freqAt (fromT));
        down (rig, p0);
        drag (rig, p1, p0);
        up (rig, p1, p0);

        check (rig.page.arcs.size() == 2 && rig.steps == 1
               && rig.lastStepLabel == "Erase points",
               "D3 an interior erase splits the arc as one labelled undo step",
               juce::String ((int) rig.page.arcs.size()) + " arcs, " + rig.lastStepLabel);
        auto* left = rig.arc (1);
        upic::Arc* right = nullptr;
        for (auto& a : rig.page.arcs) if (a.id != 1) right = &a;
        check (left != nullptr && right != nullptr && right->id == 2
               && rig.page.nextArcId == 3,
               "D3 the second span of an interior erase gets a new id");
        if (left != nullptr && right != nullptr)
        {
            check (sortedPoints (left->points) && sortedPoints (right->points)
                   && closeD (left->startTime(), 1.0) && closeD (left->endTime(), fromT)
                   && closeD (right->startTime(), toT) && closeD (right->endTime(), 5.0),
                   "D3 the erased span leaves two sorted spans at the boundaries",
                   juce::String (left->endTime(), 3) + " .. " + juce::String (right->startTime(), 3));
            check (closeD (left->points.back().freq, original.freqAt (fromT), 1e-6)
                   && closeD (right->points.front().freq, original.freqAt (toT), 1e-6)
                   && sameArcFields (*left, original) && sameArcFields (*right, original),
                   "D3 the boundary points are interpolated and the fields copied");
        }
        rig.undoLast();
        check (rig.page.arcs.size() == 1 && rig.arc (1) != nullptr
               && samePoints (rig.arc (1)->points, pts),
               "D3 undoing the interior erase restores the single arc");
    }

    // --- erasing the whole arc deletes it -----------------------------------
    {
        Rig rig;
        const std::vector<upic::ArcPoint> pts = {
            { 1.0, 220.0, 1.0f }, { 2.0, 330.0, 1.0f }, { 3.0, 440.0, 1.0f } };
        rig.addArc (1, pts);
        rig.ed.setTool (ScoreEditor::Cut);
        const auto pStart = screenAt (rig, 1.0, 220.0);
        const auto pEnd = screenAt (rig, 6.0, 220.0);
        down (rig, pStart);
        check (SelfTestAccess::cutPreviewJoinFrom (rig.ed),
               "D3 pressing an endpoint arms the join preview");
        drag (rig, pEnd, pStart);
        check (SelfTestAccess::cutPreviewDragging (rig.ed) && rig.steps == 0
               && rig.page.arcs.size() == 1,
               "D3 dragging away from an endpoint previews the trim without mutating");
        up (rig, pEnd, pStart);
        check (rig.page.arcs.empty() && rig.steps == 1
               && rig.lastStepLabel == "Erase points"
               && ! rig.dispatcher.isCommandOpen(),
               "D3 erasing the whole arc deletes it in one labelled undo step",
               rig.lastStepLabel);
        rig.undoLast();
        check (rig.page.arcs.size() == 1 && rig.arc (1) != nullptr
               && samePoints (rig.arc (1)->points, pts),
               "D3 undoing the delete restores the arc");
    }

    // --- join selected arcs: small gap keeps both endpoints -----------------
    {
        Rig rig;
        rig.addArc (1, { { 1.0, 220.0, 1.0f }, { 2.0, 330.0, 1.0f } });
        rig.addArc (2, { { 2.005, 440.0, 1.0f }, { 3.0, 550.0, 1.0f } });
        rig.arc (2)->waveformId = 9; rig.arc (2)->envelopeId = 4;
        rig.arc (2)->intensity = 0.1f; rig.arc (2)->muted = true;
        rig.arc (1)->envelopeId = 2; rig.arc (1)->intensity = 0.9f;
        const upic::Arc firstBefore = *rig.arc (1);
        const upic::Arc secondBefore = *rig.arc (2);

        rig.ed.setSelectedArcs ({ 2, 1 });
        rig.ed.joinSelectedArcs();
        check (rig.page.arcs.size() == 1 && rig.page.arcs.front().id == 1
               && rig.steps == 1 && rig.lastStepLabel == "Join the arcs"
               && ! rig.dispatcher.isCommandOpen(),
               "D3 joining two selected arcs keeps the earlier id in one undo step",
               juce::String ((int) rig.page.arcs.size()) + " arcs, " + rig.lastStepLabel);
        if (rig.page.arcs.size() == 1)
        {
            const auto& j = rig.page.arcs.front();
            check (sameArcFields (j, firstBefore),
                   "D3 the joined arc keeps the earlier arc's fields");
            check (j.points.size() == 4 && sortedPoints (j.points)
                   && closeD (j.points[0].t, 1.0) && closeD (j.points[1].t, 2.0)
                   && closeD (j.points[2].t, 2.005) && closeD (j.points[3].t, 3.0)
                   && closeD (j.points[0].freq, 220.0) && closeD (j.points[3].freq, 550.0),
                   "D3 a small gap keeps both arcs' endpoints in time order",
                   juce::String ((int) j.points.size()) + " points");
            check (rig.page.nextArcId == 3,
                   "D3 the removed arc's id is not reissued",
                   juce::String (rig.page.nextArcId));
        }

        // A later split gets the next fresh id, never the removed one.
        const bool cut = SelfTestAccess::splitArcAt (rig.ed, 1, 1.5);
        check (cut && rig.arc (3) != nullptr && rig.arc (2) == nullptr,
               "D3 a later new arc takes the next id, not the joined-away id",
               cut ? juce::String ("new id 3") : juce::String ("split refused"));
        rig.undoLast();
        rig.undoLast();
        check (rig.page.arcs.size() == 2 && rig.arc (1) != nullptr && rig.arc (2) != nullptr
               && samePoints (rig.arc (1)->points, firstBefore.points)
               && samePoints (rig.arc (2)->points, secondBefore.points)
               && sameArcFields (*rig.arc (2), secondBefore),
               "D3 undoing the join restores both arcs and the displaced arc's fields");
    }

    // --- join selected arcs: a wider gap gets one bridge point --------------
    {
        Rig rig;
        rig.addArc (1, { { 1.0, 220.0, 1.0f }, { 2.0, 440.0, 1.0f } });
        rig.addArc (2, { { 3.0, 880.0, 1.0f }, { 4.0, 1760.0, 1.0f } });
        rig.ed.setSelectedArcs ({ 2, 1 });
        rig.ed.joinSelectedArcs();
        check (rig.page.arcs.size() == 1 && rig.page.arcs.front().id == 1,
               "D3 joining in time order keeps the earlier arc even when selected second");
        if (rig.page.arcs.size() == 1)
        {
            const auto& j = rig.page.arcs.front();
            const double bridge = std::sqrt (440.0 * 880.0);
            check (j.points.size() == 5 && sortedPoints (j.points)
                   && closeD (j.points[2].t, 2.5)
                   && closeD (j.points[2].freq, bridge, 1e-6)
                   && closeD (j.points[2].i, 1.0, 1e-6),
                   "D3 a wider gap inserts one log-interpolated bridge point",
                   j.points.size() == 5 ? juce::String (j.points[2].t, 3) + " / "
                                              + juce::String (j.points[2].freq, 3)
                                        : juce::String ((int) j.points.size()) + " points");
        }
    }

    // --- join selected arcs: overlapping spans stay sorted ------------------
    {
        Rig rig;
        rig.addArc (1, { { 1.0, 220.0, 1.0f }, { 3.0, 440.0, 1.0f } });
        rig.addArc (2, { { 2.0, 330.0, 1.0f }, { 4.0, 660.0, 1.0f } });
        rig.ed.setSelectedArcs ({ 1, 2 });
        rig.ed.joinSelectedArcs();
        check (rig.page.arcs.size() == 1 && rig.page.arcs.front().id == 1
               && rig.page.arcs.front().points.size() == 4
               && sortedPoints (rig.page.arcs.front().points)
               && closeD (rig.page.arcs.front().points[0].t, 1.0)
               && closeD (rig.page.arcs.front().points[1].t, 2.0)
               && closeD (rig.page.arcs.front().points[2].t, 3.0)
               && closeD (rig.page.arcs.front().points[3].t, 4.0),
               "D3 overlapping joined arcs keep their points sorted by time");
    }

    // --- join selected arcs: over the cap thins evenly with a notice --------
    {
        Rig rig;
        std::vector<upic::ArcPoint> p1, p2;
        p1.reserve (600); p2.reserve (600);
        for (int i = 0; i < 600; ++i)
            p1.push_back ({ i * 0.001, 200.0 + i * 0.1, 1.0f });
        for (int i = 0; i < 600; ++i)
            p2.push_back ({ 2.0 + i * 0.001, 400.0 + i * 0.1, 1.0f });
        rig.addArc (1, p1);
        rig.addArc (2, p2);
        rig.ed.setSelectedArcs ({ 1, 2 });
        rig.ed.joinSelectedArcs();
        const int cap = upic::limits::kMaxPointsPerArc;
        check (rig.page.arcs.size() == 1
               && (int) rig.page.arcs.front().points.size() == cap
               && sortedPoints (rig.page.arcs.front().points)
               && rig.lastNotice.contains ("thinned out")
               && rig.steps == 1 && rig.lastStepLabel == "Join the arcs",
               "D3 a join over the point cap thins evenly and says so",
               juce::String ((int) rig.page.arcs.front().points.size()) + " points, "
                   + rig.lastNotice);
        rig.undoLast();
        check (rig.page.arcs.size() == 2 && rig.arc (1) != nullptr && rig.arc (2) != nullptr
               && rig.arc (1)->points.size() == 600 && rig.arc (2)->points.size() == 600,
               "D3 undoing the thinned join restores both arcs in full");
    }

    // --- join refuses arcs on different layers ------------------------------
    {
        Rig rig;
        rig.addArc (1, { { 1.0, 220.0, 1.0f }, { 2.0, 330.0, 1.0f } }, 0);
        rig.addArc (2, { { 3.0, 440.0, 1.0f }, { 4.0, 550.0, 1.0f } }, 1);
        const bool joined = SelfTestAccess::joinArcs (rig.ed, 1, 2);
        check (! joined && rig.page.arcs.size() == 2 && rig.steps == 0
               && ! rig.dispatcher.isCommandOpen() && rig.lastNotice.contains ("same layer"),
               "D3 joining arcs on different layers refuses with a notice",
               rig.lastNotice);

        rig.lastNotice.clear();
        rig.ed.setSelectedArcs ({ 1, 2 }); // the selection stays layer-aware: only arc 1
        check (rig.ed.getSelectedArcs().size() == 1,
               "D3 the selection only holds arcs of the current layer");
        rig.ed.joinSelectedArcs();
        check (rig.page.arcs.size() == 2 && rig.steps == 0
               && ! rig.dispatcher.isCommandOpen() && rig.lastNotice.isNotEmpty(),
               "D3 joining without exactly two selected arcs refuses and changes nothing",
               rig.lastNotice);
    }

    // --- dragging an endpoint to another arc's endpoint joins them ----------
    {
        Rig rig;
        rig.addArc (5, { { 1.0, 220.0, 1.0f }, { 2.0, 330.0, 1.0f } });
        rig.addArc (10, { { 3.0, 440.0, 1.0f }, { 4.0, 550.0, 1.0f } });
        rig.ed.setTool (ScoreEditor::Cut);
        const auto from = screenAt (rig, 2.0, 330.0);
        const auto to = screenAt (rig, 3.0, 440.0);
        down (rig, from);
        check (SelfTestAccess::cutPreviewJoinFrom (rig.ed) && rig.steps == 0,
               "D3 an endpoint press shows the join source and changes nothing");
        drag (rig, to, from);
        check (SelfTestAccess::cutPreviewJoinTo (rig.ed)
               && ! SelfTestAccess::cutPreviewDragging (rig.ed),
               "D3 dragging onto another endpoint previews the join target");
        up (rig, to, from);
        check (rig.page.arcs.size() == 1 && rig.page.arcs.front().id == 5
               && rig.steps == 1 && rig.lastStepLabel == "Join the arcs"
               && rig.page.arcs.front().points.size() == 5,
               "D3 an endpoint-to-endpoint drag joins the arcs in one undo step",
               juce::String ((int) rig.page.arcs.size()) + " arcs, " + rig.lastStepLabel);
        rig.undoLast();
        check (rig.page.arcs.size() == 2 && rig.arc (5) != nullptr && rig.arc (10) != nullptr,
               "D3 undoing the endpoint-drag join restores both arcs");

        // Reversed drag (later arc first) still keeps the earlier arc's id.
        const auto p10 = screenAt (rig, 3.0, 440.0);
        const auto p5 = screenAt (rig, 2.0, 330.0);
        down (rig, p10);
        drag (rig, p5, p10);
        up (rig, p5, p10);
        check (rig.page.arcs.size() == 1 && rig.page.arcs.front().id == 5,
               "D3 dragging backwards still joins in time order and keeps the earlier id",
               rig.page.arcs.empty() ? juce::String ("none")
                                     : juce::String (rig.page.arcs.front().id));
    }
}
