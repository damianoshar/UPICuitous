#include "../ExactValue.h"
#include <JuceHeader.h>
#include "SelfTest.h"
#include "ScoreTestAccess.h"
#include "../ScoreEditor.h"
#include "../StampBrush.h"
#include "../CommandDispatcher.h"
#include "../ToolOptionsPopup.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

//==============================================================================
// D5: the stamp and repeat brush.
//
// The pure header (Source/StampBrush.h) owns the spacing resolution, the copy
// transposition and the copy budget, so the suite pins them without a window.
// The editor rig then drives the shared gesture path: a click places one
// transposed copy at the pointer, a drag repeats at the spacing, follow pitch
// tracks the pointer, copies are independent value clones, overflow stops at
// the limit with a notice and no partial copy, the whole gesture is one
// "Stamp the arc" undo step, a missing stamp arc refuses cleanly, the preview
// never touches the model, and the tool-options card and the session carry the
// view preferences.

namespace
{
    namespace st = upic::stamp;

    bool closeD (double a, double b, double tol = 1e-9)
    {
        return std::abs (a - b) <= tol * juce::jmax (1.0, juce::jmax (std::abs (a), std::abs (b)));
    }

    bool samePoint (const upic::ArcPoint& a, const upic::ArcPoint& b, double tol = 1e-9)
    {
        return closeD (a.t, b.t, tol) && closeD (a.freq, b.freq, tol)
            && std::abs (a.i - b.i) <= 1e-6f;
    }

    bool samePoints (const std::vector<upic::ArcPoint>& a, const std::vector<upic::ArcPoint>& b,
                     double tol = 1e-9)
    {
        if (a.size() != b.size()) return false;
        for (size_t i = 0; i < a.size(); ++i)
            if (! samePoint (a[i], b[i], tol)) return false;
        return true;
    }

    bool sortedPoints (const std::vector<upic::ArcPoint>& pts)
    {
        for (size_t i = 1; i < pts.size(); ++i)
            if (pts[i].t < pts[i - 1].t) return false;
        return true;
    }

    // Copies carry every other field of the stamp arc.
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
            && closeD (x.pmI2, y.pmI2) && closeD (x.pmI3, y.pmI3)
            && x.stepDivisions == y.stepDivisions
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

        upic::CommandDispatcher dispatcher;
        int steps = 0;
        juce::String lastStepLabel;
        juce::String lastNotice;
        int noticeCount = 0;
        std::vector<upic::PieceModel> undoModels;

        int editsStarted = 0, editsEnded = 0, editsCancelled = 0;
        juce::String lastEditLabel;

        Rig()
        {
            waves.emplace_back (7, "Red", juce::Colours::red);
            page.durationSec = 8.0;

            ed.setModelLock (&lock);
            ed.bind (&page, &waves, &playhead, [this] { dispatcher.reportChange (true); });
            ed.setSize (800, 400);

            ed.onNotice = [this] (const juce::String& what)
            {
                lastNotice = what;
                ++noticeCount;
            };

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
                [] (bool) {},
                [] {});

            ed.onEditStart = [this] (const juce::String& what)
            {
                ++editsStarted;
                lastEditLabel = what;
                dispatcher.beginCommand (what);
            };
            ed.onEditEnd = [this] { ++editsEnded; dispatcher.endCommand(); };
            ed.onEditCancel = [this] { ++editsCancelled; dispatcher.cancelCommand(); };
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

    void dragLine (Rig& rig, double t0, double f0, double t1, double f1)
    {
        rig.ed.setSnap (false);
        rig.ed.setTool (ScoreEditor::Line);
        const auto p0 = screenAt (rig, t0, f0);
        const auto p1 = screenAt (rig, t1, f1);
        down (rig, p0);
        drag (rig, p1, p0);
        up (rig, p1, p0);
    }

    // A click of the Stamp tool at the given time/pitch screen position.
    void stampClick (Rig& rig, double t, double f)
    {
        const auto p = screenAt (rig, t, f);
        down (rig, p);
        up (rig, p, p);
    }
}

void upic::runStampChecks (upic::SelfTest& t)
{
    auto check = [&t] (bool ok, const juce::String& name, const juce::String& detail = {})
    {
        t.check (ok, name, detail);
    };

    // --- the settings normalise and the spacing resolves -------------------
    {
        const st::StampSettings def;
        check (def.spacingMode == st::SpacingMode::Seconds
               && upic::exactlyEqual (def.spacingSeconds, 0.5) && def.spacingSteps == 1
               && ! def.followPitch && def.maxCopies == 64,
               "D5 the stamp settings default to half-second spacing, no follow pitch and 64 copies");

        st::StampSettings bad;
        bad.spacingMode = (st::SpacingMode) 99;
        bad.spacingSeconds = 1000.0;
        bad.spacingSteps = 0;
        bad.maxCopies = 9999;
        bad.followPitch = true;
        const auto n = st::normalise (bad);
        check ((int) n.spacingMode == (int) st::SpacingMode::GridSteps
               && upic::exactlyEqual (n.spacingSeconds, st::kMaxSpacingSeconds)
               && n.spacingSteps == st::kMinSpacingSteps
               && n.maxCopies == st::kMaxMaxCopies && n.followPitch,
               "D5 the stamp settings clamp every value into its domain");

        st::StampSettings nan;
        nan.spacingSeconds = std::numeric_limits<double>::quiet_NaN();
        check (upic::exactlyEqual (st::normalise (nan).spacingSeconds, 0.5),
               "D5 a non-finite spacing falls back to the default");

        st::StampSettings sec;
        sec.spacingMode = st::SpacingMode::Seconds;
        sec.spacingSeconds = 0.75;
        sec.spacingSteps = 3;
        check (closeD (st::resolveSpacingSeconds (sec, 4.0), 0.75),
               "D5 seconds mode uses the seconds value even with the time grid on");

        st::StampSettings grid;
        grid.spacingMode = st::SpacingMode::GridSteps;
        grid.spacingSeconds = 0.75;
        grid.spacingSteps = 3;
        check (closeD (st::resolveSpacingSeconds (grid, 4.0), 0.75)
               && closeD (st::resolveSpacingSeconds (grid, 2.0), 1.5),
               "D5 grid-step mode measures spacing in 1/timeGrid seconds");
        check (closeD (st::resolveSpacingSeconds (grid, 0.0), 0.75),
               "D5 with the time grid off, grid-step mode falls back to the seconds value");

        check (st::spacingReached (0.5, 1.0, 0.5)
               && ! st::spacingReached (0.5, 0.9, 0.5)
               && st::spacingReached (1.0, 0.5, 0.5)
               && ! st::spacingReached (0.5, 1.0, 0.0),
               "D5 spacing is reached at or beyond the interval in either direction");

        st::StampSettings max5; max5.maxCopies = 5;
        check (st::copiesRemaining (max5, 0, 0) == 5
               && st::copiesRemaining (max5, 3, 0) == 2
               && st::copiesRemaining (max5, 5, 0) == 0
               && st::copiesRemaining (max5, 0, upic::limits::kMaxArcsPerPage - 3) == 3
               && st::copiesRemaining (max5, 0, upic::limits::kMaxArcsPerPage) == 0,
               "D5 the copy budget is the smaller of the settings max and the page's free room");
        check (st::hasRoomForCopy (max5, 4, 0) && ! st::hasRoomForCopy (max5, 5, 0),
               "D5 hasRoomForCopy reports the last copy before the limit");
    }

    // --- copyPoints: transposition, contour, clamps -------------------------*
    {
        const std::vector<upic::ArcPoint> src = {
            { 1.0, 220.0, 1.0f }, { 2.0, 330.0, 0.4f }, { 3.0, 440.0, 0.7f }
        };
        const auto copy = st::copyPoints (src, 4.0, 440.0, 8.0);
        const std::vector<upic::ArcPoint> want = {
            { 4.0, 440.0, 1.0f }, { 5.0, 660.0, 0.4f }, { 6.0, 880.0, 0.7f }
        };
        check (samePoints (copy, want) && sortedPoints (copy),
               "D5 a copy maps the stamp's first point to the pointer and preserves the contour",
               juce::String ((int) copy.size()) + " points");

        // A contour proportional copy keeps the internal ratio exactly.
        check (closeD (copy[1].freq / copy[0].freq, src[1].freq / src[0].freq)
               && closeD (copy[2].freq / copy[0].freq, src[2].freq / src[0].freq),
               "D5 the copy's internal pitch ratios equal the stamp's");

        const auto clampedTime = st::copyPoints (src, 7.5, 440.0, 8.0);
        bool inPage = clampedTime.size() == src.size();
        for (const auto& p : clampedTime)
            inPage = inPage && p.t >= 0.0 && p.t <= 8.0;
        check (inPage && sortedPoints (clampedTime) && closeD (clampedTime.front().t, 7.5),
               "D5 copy points past the page's end clamp to the page and stay sorted");

        const auto clampedFreq = st::copyPoints (src, 4.0, 12000.0, 8.0);
        bool inRange = clampedFreq.size() == src.size();
        for (const auto& p : clampedFreq)
            inRange = inRange && p.freq >= upic::kMinFreq && p.freq <= upic::kMaxFreq;
        check (inRange && closeD (clampedFreq.front().freq, 12000.0)
               && upic::exactlyEqual (clampedFreq.back().freq, upic::kMaxFreq),
               "D5 copy points past the frequency ceiling clamp to the allowed range");

        const std::vector<upic::ArcPoint> falling = {
            { 1.0, 440.0, 1.0f }, { 2.0, 220.0, 1.0f }
        };
        const auto lowFreq = st::copyPoints (falling, 4.0, 0.0001, 8.0);
        check (! lowFreq.empty() && upic::exactlyEqual (lowFreq.front().freq, upic::kMinFreq)
               && upic::exactlyEqual (lowFreq.back().freq, upic::kMinFreq),
               "D5 a pointer below the frequency floor clamps to the allowed minimum",
               lowFreq.empty() ? juce::String ("empty")
                               : juce::String (lowFreq.front().freq, 4) + ", "
                                     + juce::String (lowFreq.back().freq, 4));

        check (st::copyPoints ({}, 1.0, 440.0, 8.0).empty(),
               "D5 an empty stamp has no copy points");
    }

    // --- a click places one transposed copy at the pointer ------------------
    {
        Rig rig;
        rig.addArc (1, { { 1.0, 220.0, 1.0f }, { 2.0, 330.0, 0.4f }, { 3.0, 440.0, 0.7f } });
        auto* src = rig.arc (1);
        src->waveformId = 3;
        src->envelopeId = 5;
        src->intensity = 0.7f;
        src->mode = 0;
        src->sampleId = 2;
        src->refFreq = 330.0;
        src->pitchMode = 1;
        src->reversed = true;
        src->waveUse = 2;
        src->modRate = 2.5;
        src->modDepth = 0.3;
        src->pmRatio = 1.5;
        src->pmIndex = 2.0;
        src->pmIndexEnv = 1;
        src->pmFeedback = 0.25;
        src->pmOps = 4;
        src->stepDivisions = 7;
        src->amplitudeTableId = 4;
        src->channelId = 2;
        src->space = 3;

        const std::vector<upic::ArcPoint> sourceBefore = src->points;

        rig.ed.setStampSettings (st::StampSettings{});
        rig.ed.setSelectedArc (1);
        rig.ed.setTool (ScoreEditor::Stamp);
        check (rig.ed.getTool() == ScoreEditor::Stamp && ScoreTestAccess::toolName (rig.ed) == "Stamp",
               "D5 the Stamp tool is selectable and named Stamp");

        const auto p = screenAt (rig, 4.0, 440.0);
        const double pt = rig.ed.xToTime (p.x);
        const double pf = rig.ed.yToFreq (p.y);
        down (rig, p);

        check (ScoreTestAccess::stampPreviewShown (rig.ed)
               && ScoreTestAccess::stampPreviewPoints (rig.ed).size() == 3,
               "D5 the stamp preview outlines the next copy while the gesture is open");

        up (rig, p, p);

        check (rig.page.arcs.size() == 2 && rig.page.nextArcId == 3
               && rig.steps == 1 && rig.lastStepLabel == "Stamp the arc"
               && rig.editsStarted == 1 && rig.editsEnded == 1 && rig.editsCancelled == 0
               && ! rig.dispatcher.isCommandOpen(),
               "D5 a click stamps one copy in one undo step labelled 'Stamp the arc'",
               rig.lastStepLabel + ", " + juce::String (rig.steps) + " steps");
        check (! ScoreTestAccess::stampPreviewShown (rig.ed)
               && ScoreTestAccess::stampPreviewPoints (rig.ed).empty(),
               "D5 the stamp preview clears when the gesture ends");

        auto* copy = rig.arc (2);
        auto* source = rig.arc (1);
        check (copy != nullptr && source != nullptr && sameArcFields (*copy, *source),
               "D5 the stamped copy carries every material field of the stamp arc");
        if (copy != nullptr)
        {
            const double ratio = pf / 220.0;
            const std::vector<upic::ArcPoint> want = {
                { pt, 220.0 * ratio, 1.0f },
                { pt + 1.0, 330.0 * ratio, 0.4f },
                { pt + 2.0, 440.0 * ratio, 0.7f }
            };
            check (samePoints (copy->points, want, 1e-6),
                   "D5 the click copy maps the stamp's first point to the pointer and keeps its contour",
                   juce::String ((int) copy->points.size()) + " points");
            check (sortedPoints (copy->points),
                   "D5 the stamped copy's points stay sorted by time");
        }
        check (source != nullptr && samePoints (source->points, sourceBefore),
               "D5 the stamp arc itself is unchanged by the stamp");

        rig.undoLast();
        check (rig.page.arcs.size() == 1 && rig.page.arcs[0].id == 1
               && rig.page.nextArcId == 2,
               "D5 undoing the stamp removes the copy in one step",
               juce::String ((int) rig.page.arcs.size()) + " arcs, next "
                   + juce::String (rig.page.nextArcId));
    }

    // --- follow pitch on and off --------------------------------------------
    {
        Rig rig;
        rig.addArc (1, { { 1.0, 220.0, 1.0f }, { 2.0, 330.0, 1.0f } });
        st::StampSettings s;
        s.spacingSeconds = 0.4;
        s.followPitch = true;
        s.maxCopies = 64;
        rig.ed.setStampSettings (s);
        rig.ed.setSelectedArc (1);
        rig.ed.setTool (ScoreEditor::Stamp);

        const auto p0 = screenAt (rig, 0.5, 220.0);
        const double baseF = rig.ed.yToFreq (p0.y);
        down (rig, p0);

        // drag to 1.0 s at 440 Hz; spacing 0.4 is exceeded.
        const auto p1 = screenAt (rig, 1.0, 440.0);
        drag (rig, p1, p0);
        // drag to 1.5 s at 110 Hz.
        const auto p2 = screenAt (rig, 1.5, 110.0);
        drag (rig, p2, p0);
        up (rig, p2, p0);

        check (rig.page.arcs.size() == 4 && rig.steps == 1
               && rig.lastStepLabel == "Stamp the arc",
               "D5 dragging with follow pitch makes one step for the whole stroke",
               juce::String ((int) rig.page.arcs.size()) + " arcs, "
                   + juce::String (rig.steps) + " steps");

        auto* c1 = rig.arc (2);
        auto* c2 = rig.arc (3);
        auto* c3 = rig.arc (4);
        check (c1 != nullptr && c2 != nullptr && c3 != nullptr,
               "D5 follow pitch drag places a copy at each reached spacing");
        if (c1 != nullptr && c2 != nullptr && c3 != nullptr)
        {
            const double f1 = rig.ed.yToFreq (p1.y);
            const double f2 = rig.ed.yToFreq (p2.y);
            check (closeD (c1->points[0].freq, baseF, 1e-6)
                   && closeD (c1->points[1].freq, baseF * 1.5, 1e-6),
                   "D5 the first follow-pitch copy maps to the press pitch",
                   juce::String (c1->points[0].freq, 3));
            check (closeD (c2->points[0].freq, f1, 1e-6)
                   && closeD (c2->points[1].freq, f1 * 1.5, 1e-6),
                   "D5 each follow-pitch copy maps the stamp's first point to the pointer pitch",
                   juce::String (c2->points[0].freq, 3) + " vs " + juce::String (f1, 3));
            check (closeD (c3->points[0].freq, f2, 1e-6)
                   && closeD (c3->points[1].freq, f2 * 1.5, 1e-6),
                   "D5 a later follow-pitch copy picks up the pointer's new pitch",
                   juce::String (c3->points[0].freq, 3) + " vs " + juce::String (f2, 3));
        }

        // With follow pitch off, the same pointer path keeps the press pitch.
        Rig off;
        off.addArc (1, { { 1.0, 220.0, 1.0f }, { 2.0, 330.0, 1.0f } });
        s.followPitch = false;
        off.ed.setStampSettings (s);
        off.ed.setSelectedArc (1);
        off.ed.setTool (ScoreEditor::Stamp);
        const auto q0 = screenAt (off, 0.5, 220.0);
        const double qBase = off.ed.yToFreq (q0.y);
        down (off, q0);
        const auto q1 = screenAt (off, 1.0, 440.0);
        drag (off, q1, q0);
        up (off, q1, q0);
        auto* qc1 = off.arc (2);
        auto* qc2 = off.arc (3);
        check (qc1 != nullptr && qc2 != nullptr
               && closeD (qc1->points[0].freq, qBase, 1e-6)
               && closeD (qc2->points[0].freq, qBase, 1e-6)
               && closeD (qc2->points[1].freq, qBase * 1.5, 1e-6),
               "D5 with follow pitch off every copy keeps the first copy's transposition",
               qc2 != nullptr ? juce::String (qc2->points[0].freq, 3) : juce::String ("none"));
    }

    // --- a drag at fixed spacing places the expected count and times --------
    {
        Rig rig;
        rig.addArc (1, { { 1.0, 220.0, 1.0f }, { 1.5, 330.0, 0.5f } });
        const std::vector<upic::ArcPoint> sourceBefore = rig.arc (1)->points;
        st::StampSettings s;
        s.spacingSeconds = 0.4;
        s.followPitch = false;
        s.maxCopies = 64;
        rig.ed.setStampSettings (s);
        rig.ed.setSelectedArc (1);
        rig.ed.setTool (ScoreEditor::Stamp);

        const auto pPress = screenAt (rig, 0.5, 220.0);
        const auto p075 = screenAt (rig, 0.75, 220.0);
        const auto p100 = screenAt (rig, 1.0, 220.0);
        const auto p125 = screenAt (rig, 1.25, 220.0);
        const auto p150 = screenAt (rig, 1.5, 220.0);
        const auto p175 = screenAt (rig, 1.75, 220.0);
        const auto p200 = screenAt (rig, 2.0, 220.0);
        const double tPress = rig.ed.xToTime (pPress.x);
        const double t100 = rig.ed.xToTime (p100.x);
        const double t150 = rig.ed.xToTime (p150.x);
        const double t200 = rig.ed.xToTime (p200.x);

        down (rig, pPress);
        drag (rig, p075, pPress);   // 0.25 s: not yet at the 0.4 s spacing
        check (rig.page.arcs.size() == 2,
               "D5 a drag inside the spacing does not place another copy",
               juce::String ((int) rig.page.arcs.size()) + " arcs");

        drag (rig, p100, pPress);   // 0.5 s: reaches the spacing
        drag (rig, p125, pPress);   // 0.25 s since the last copy
        drag (rig, p150, pPress);   // reaches again
        drag (rig, p175, pPress);
        drag (rig, p200, pPress);   // reaches again
        up (rig, p200, pPress);

        check (rig.page.arcs.size() == 5 && rig.page.nextArcId == 6
               && rig.steps == 1 && rig.lastStepLabel == "Stamp the arc"
               && rig.editsStarted == 1 && rig.editsEnded == 1 && rig.editsCancelled == 0
               && ! rig.dispatcher.isCommandOpen(),
               "D5 a drag at fixed spacing makes one copy per spacing in one undo step",
               juce::String ((int) rig.page.arcs.size()) + " arcs, "
                   + juce::String (rig.steps) + " steps");

        auto* c1 = rig.arc (2);
        auto* c2 = rig.arc (3);
        auto* c3 = rig.arc (4);
        auto* c4 = rig.arc (5);
        check (c1 != nullptr && c2 != nullptr && c3 != nullptr && c4 != nullptr,
               "D5 the spacing drag gives every copy a fresh id");
        if (c1 != nullptr && c2 != nullptr && c3 != nullptr && c4 != nullptr)
        {
            check (closeD (c1->points.front().t, tPress, 1e-6)
                   && closeD (c2->points.front().t, t100, 1e-6)
                   && closeD (c3->points.front().t, t150, 1e-6)
                   && closeD (c4->points.front().t, t200, 1e-6),
                   "D5 the repeated copies sit at the expected pointer times",
                   juce::String (c1->points.front().t, 3) + ", "
                       + juce::String (c2->points.front().t, 3) + ", "
                       + juce::String (c3->points.front().t, 3) + ", "
                       + juce::String (c4->points.front().t, 3));
            bool shapes = true;
            for (auto* c : { c1, c2, c3, c4 })
                shapes = shapes && c->points.size() == 2
                      && closeD (c->points[1].t - c->points[0].t, 0.5, 1e-6)
                      && closeD (c->points[0].freq / c->points[1].freq, 220.0 / 330.0, 1e-6);
            check (shapes, "D5 every repeated copy keeps the stamp's time span and pitch contour");
        }
        check (samePoints (rig.arc (1)->points, sourceBefore),
               "D5 repeating copies never modifies the stamp arc");

        rig.undoLast();
        check (rig.page.arcs.size() == 1 && rig.page.nextArcId == 2,
               "D5 undoing the repeated stamp removes every copy in one step",
               juce::String ((int) rig.page.arcs.size()) + " arcs, next "
                   + juce::String (rig.page.nextArcId));

        // The grid-step mode drives the same spacing from the page's time grid.
        Rig grid;
        grid.addArc (1, { { 1.0, 220.0, 1.0f }, { 1.5, 330.0, 0.5f } });
        grid.ed.setTimeGrid (5.0);   // one grid step = 0.2 s
        st::StampSettings gs;
        gs.spacingMode = st::SpacingMode::GridSteps;
        gs.spacingSeconds = 5.0;     // must not be used while the grid is on
        gs.spacingSteps = 2;         // 2 * 0.2 = 0.4 s
        gs.maxCopies = 64;
        grid.ed.setStampSettings (gs);
        grid.ed.setSelectedArc (1);
        grid.ed.setTool (ScoreEditor::Stamp);
        const auto gPress = screenAt (grid, 0.5, 220.0);
        const auto g075 = screenAt (grid, 0.75, 220.0);
        const auto g100 = screenAt (grid, 1.0, 220.0);
        const auto g150 = screenAt (grid, 1.5, 220.0);
        down (grid, gPress);
        drag (grid, g075, gPress);
        const int afterInside = (int) grid.page.arcs.size();
        drag (grid, g100, gPress);
        drag (grid, g150, gPress);
        up (grid, g150, gPress);
        check (afterInside == 2 && grid.page.arcs.size() == 4
               && grid.steps == 1 && grid.lastStepLabel == "Stamp the arc",
               "D5 grid-step spacing repeats the stamp on the time grid",
               juce::String ((int) grid.page.arcs.size()) + " arcs, "
                   + juce::String ((int) afterInside) + " inside");
    }

    // --- copies are independent of the stamp and of each other --------------
    {
        Rig rig;
        rig.addArc (1, { { 1.0, 220.0, 1.0f }, { 2.0, 330.0, 1.0f } });
        rig.ed.setSelectedArc (1);
        rig.ed.setTool (ScoreEditor::Stamp);
        st::StampSettings s;
        s.spacingSeconds = 0.5;
        rig.ed.setStampSettings (s);
        stampClick (rig, 3.0, 440.0);

        auto* src = rig.arc (1);
        auto* copy = rig.arc (2);
        check (src != nullptr && copy != nullptr && rig.page.arcs.size() == 2,
               "D5 the independence check starts with a stamp and one copy");
        if (src != nullptr && copy != nullptr)
        {
            const std::vector<upic::ArcPoint> sourcePts = src->points;
            rig.ed.setSelectedArc (2);
            rig.ed.setSelectionFreq (copy->points.front().freq * 2.0);
            check (samePoints (rig.arc (1)->points, sourcePts),
                   "D5 editing the copy does not move or retune the stamp arc");
            const std::vector<upic::ArcPoint> copyPts = rig.arc (2)->points;
            rig.ed.setSelectedArc (1);
            rig.ed.setSelectionTime (5.0);
            check (rig.arc (2) != nullptr && samePoints (rig.arc (2)->points, copyPts),
                   "D5 editing the stamp arc does not move its copies");
            rig.ed.setSelectedArc (2);
            rig.ed.deleteSelected();
            check (rig.page.arcs.size() == 1 && rig.arc (1) != nullptr,
                   "D5 deleting a copy leaves the stamp arc intact");
        }
    }

    // --- overflow stops at the settings limit with a notice -----------------
    {
        Rig rig;
        rig.addArc (1, { { 1.0, 220.0, 1.0f }, { 1.2, 260.0, 1.0f } });
        st::StampSettings s;
        s.spacingSeconds = 0.4;
        s.maxCopies = 3;
        rig.ed.setStampSettings (s);
        rig.ed.setSelectedArc (1);
        rig.ed.setTool (ScoreEditor::Stamp);

        const auto pPress = screenAt (rig, 0.5, 220.0);
        down (rig, pPress);
        for (double tt : { 1.0, 1.5, 2.0, 2.5 })
            drag (rig, screenAt (rig, tt, 220.0), pPress);
        up (rig, screenAt (rig, 2.5, 220.0), pPress);

        check (rig.page.arcs.size() == 4 && rig.page.nextArcId == 5
               && rig.steps == 1 && rig.lastStepLabel == "Stamp the arc"
               && rig.noticeCount == 1
               && rig.lastNotice.contains ("limit of 3"),
               "D5 reaching the settings' max stops with one notice and no extra copy",
               juce::String ((int) rig.page.arcs.size()) + " arcs, notice: " + rig.lastNotice);
        bool whole = true;
        for (int id = 2; id <= 4; ++id)
        {
            auto* c = rig.arc (id);
            whole = whole && c != nullptr && c->points.size() == 2;
        }
        check (whole, "D5 the copies placed before the limit are whole and are kept");
        rig.undoLast();
        check (rig.page.arcs.size() == 1 && rig.page.nextArcId == 2,
               "D5 undoing an overflowed stamp removes the copies it did place");
    }

    // --- overflow stops at the page's kMaxArcsPerPage with a notice ---------
    {
        Rig rig;
        rig.page.arcs.reserve (upic::limits::kMaxArcsPerPage);
        for (int i = 1; i < upic::limits::kMaxArcsPerPage; ++i)
        {
            upic::Arc a;
            a.id = i;
            a.mode = 0;
            if (i == 1) a.points = { { 1.0, 220.0, 1.0f }, { 1.5, 330.0, 1.0f } };
            else a.points = { { 1.0 + 0.0005 * i, 220.0, 1.0f } };
            rig.page.arcs.push_back (std::move (a));
        }
        rig.page.nextArcId = upic::limits::kMaxArcsPerPage;
        st::StampSettings s;
        s.spacingSeconds = 0.4;
        s.maxCopies = 64;
        rig.ed.setStampSettings (s);
        rig.ed.setSelectedArc (1);
        rig.ed.setTool (ScoreEditor::Stamp);

        const auto pPress = screenAt (rig, 0.5, 220.0);
        down (rig, pPress);
        drag (rig, screenAt (rig, 1.0, 220.0), pPress);   // room for the first copy only
        drag (rig, screenAt (rig, 1.5, 220.0), pPress);   // page full: overflow
        up (rig, screenAt (rig, 1.5, 220.0), pPress);

        check ((int) rig.page.arcs.size() == upic::limits::kMaxArcsPerPage
               && rig.page.arcs.back().id == upic::limits::kMaxArcsPerPage
               && rig.page.arcs.back().points.size() == 2
               && rig.steps == 1 && rig.lastStepLabel == "Stamp the arc"
               && rig.noticeCount == 1
               && rig.lastNotice.contains (juce::String (upic::limits::kMaxArcsPerPage)),
               "D5 overflow at kMaxArcsPerPage stops with a notice and adds no partial copy",
               juce::String ((int) rig.page.arcs.size()) + " arcs, notice: " + rig.lastNotice);

        // A press on a full page refuses before opening a transaction.
        const int stepsBefore = rig.steps;
        const int startedBefore = rig.editsStarted;
        const int noticesBefore = rig.noticeCount;
        down (rig, screenAt (rig, 2.0, 220.0));
        up (rig, screenAt (rig, 2.0, 220.0), screenAt (rig, 2.0, 220.0));
        check ((int) rig.page.arcs.size() == upic::limits::kMaxArcsPerPage
               && rig.steps == stepsBefore && rig.editsStarted == startedBefore
               && rig.noticeCount == noticesBefore + 1
               && rig.lastNotice.contains ("before stamping"),
               "D5 a stamp pressed on a full page refuses cleanly without opening a step",
               rig.lastNotice);
    }

    // --- no stamp arc refuses cleanly ---------------------------------------
    {
        Rig rig;
        rig.ed.setTool (ScoreEditor::Stamp);
        stampClick (rig, 2.0, 220.0);
        check (rig.page.arcs.empty() && rig.steps == 0
               && rig.editsStarted == 0 && rig.editsEnded == 0
               && ! rig.dispatcher.isCommandOpen()
               && ! rig.lastNotice.isEmpty(),
               "D5 stamping with no stamp arc refuses with a notice and no step",
               rig.lastNotice);

        // An arc on another layer is not a stamp for the current layer.
        Rig other;
        other.addArc (1, { { 1.0, 220.0, 1.0f }, { 2.0, 330.0, 1.0f } }, 0);
        other.ed.setLayer (1);
        other.ed.setSelectedArc (1);
        other.ed.setTool (ScoreEditor::Stamp);
        other.noticeCount = 0;
        other.lastNotice.clear();
        stampClick (other, 2.0, 220.0);
        check (other.page.arcs.size() == 1 && other.steps == 0
               && other.editsStarted == 0 && ! other.lastNotice.isEmpty(),
               "D5 an arc on another layer is not used as the stamp",
               other.lastNotice);

        // A selected stamp arc with no points refuses with a notice.
        Rig empty;
        empty.addArc (1, {});
        empty.ed.setSelectedArc (1);
        empty.ed.setTool (ScoreEditor::Stamp);
        stampClick (empty, 2.0, 220.0);
        check (empty.page.arcs.size() == 1 && empty.steps == 0
               && empty.editsStarted == 0 && ! empty.lastNotice.isEmpty(),
               "D5 an empty stamp arc refuses with a notice and no step",
               empty.lastNotice);
    }

    // --- the stamp arc: first selected, else the last arc touched -----------
    {
        Rig rig;
        rig.addArc (1, { { 1.0, 100.0, 1.0f }, { 2.0, 200.0, 1.0f } });
        rig.addArc (2, { { 1.0, 300.0, 1.0f }, { 2.0, 450.0, 1.0f } });
        rig.ed.setSelectedArcs ({ 2, 1 });
        check (ScoreTestAccess::stampArcId (rig.ed) == 2,
               "D5 with several selected arcs the first selected is the stamp");
        rig.ed.setTool (ScoreEditor::Stamp);
        const auto p = screenAt (rig, 4.0, 600.0);
        const double pf = rig.ed.yToFreq (p.y);
        down (rig, p);
        up (rig, p, p);

        auto* c = rig.arc (3);
        check (c != nullptr && c->points.size() == 2
               && closeD (c->points[0].freq, pf, 1e-6)
               && closeD (c->points[1].freq, pf * 1.5, 1e-6),
               "D5 the first selected arc supplies the contour (ratio 300:450, not 100:200)",
               c != nullptr && c->points.size() == 2 ? juce::String (c->points[1].freq, 3)
                                                     : juce::String ("none"));

        // The last drawn arc is the fallback when nothing is selected.
        Rig last;
        dragLine (last, 1.0, 220.0, 2.0, 440.0);
        auto* drawn = last.arc (1);
        check (drawn != nullptr && ! drawn->points.empty() && last.steps == 1,
               "D5 the fallback setup draws an arc with the Line tool");
        if (drawn != nullptr)
        {
            const std::vector<upic::ArcPoint> drawnPts = drawn->points;
            last.ed.setSelectedArcs ({});
            check (ScoreTestAccess::lastTouchedArcId (last.ed) == 1
                   && ScoreTestAccess::stampArcId (last.ed) == 1,
                   "D5 with nothing selected the last arc touched is the stamp");
            st::StampSettings s;
            s.spacingSeconds = 0.5;
            last.ed.setStampSettings (s);
            last.ed.setTool (ScoreEditor::Stamp);
            const auto lp = screenAt (last, 4.0, 440.0);
            const double lpt = last.ed.xToTime (lp.x);
            const double lpf = last.ed.yToFreq (lp.y);
            down (last, lp);
            up (last, lp, lp);

            auto* lc = last.arc (2);
            check (lc != nullptr && last.page.arcs.size() == 2 && last.steps == 2
                   && last.lastStepLabel == "Stamp the arc",
                   "D5 the last-touched fallback stamps a copy in one new step",
                   juce::String ((int) last.page.arcs.size()) + " arcs, "
                       + juce::String (last.steps) + " steps");
            if (lc != nullptr)
            {
                const auto want = st::copyPoints (drawnPts, lpt, lpf, last.page.durationSec);
                check (samePoints (lc->points, want, 1e-6),
                       "D5 the fallback copy transposes the drawn arc at the pointer");
            }
        }
    }

    // --- the preview never touches the model --------------------------------
    {
        Rig rig;
        rig.addArc (1, { { 1.0, 220.0, 1.0f }, { 1.5, 330.0, 1.0f } });
        st::StampSettings s;
        s.spacingSeconds = 0.4;
        s.followPitch = false;
        rig.ed.setStampSettings (s);
        rig.ed.setSelectedArc (1);
        rig.ed.setTool (ScoreEditor::Stamp);

        check (ScoreTestAccess::stampPreviewPoints (rig.ed).empty(),
               "D5 with no open gesture the stamp preview is empty");

        const auto pPress = screenAt (rig, 0.5, 220.0);
        const double baseF = rig.ed.yToFreq (pPress.y);
        down (rig, pPress);

        const int arcsAfterPress = (int) rig.page.arcs.size();
        const std::vector<upic::ArcPoint> sourcePts = rig.arc (1)->points;
        const auto preview0 = ScoreTestAccess::stampPreviewPoints (rig.ed);
        check (arcsAfterPress == 2 && preview0.size() == 2
               && (int) rig.page.arcs.size() == arcsAfterPress
               && samePoints (rig.arc (1)->points, sourcePts),
               "D5 building the stamp preview leaves the model unchanged",
               juce::String ((int) preview0.size()) + " preview points");

        const auto pInside = screenAt (rig, 0.7, 600.0);   // 0.2 s < 0.4 s spacing
        drag (rig, pInside, pPress);
        const auto preview1 = ScoreTestAccess::stampPreviewPoints (rig.ed);
        const double insideT = rig.ed.xToTime (pInside.x);
        check ((int) rig.page.arcs.size() == arcsAfterPress && preview1.size() == 2
               && std::abs (preview1[0].x - rig.ed.timeToX (insideT)) < 1.0f
               && std::abs (preview1[0].y - rig.ed.freqToY (baseF)) < 1.0f
               && rig.steps == 0 && rig.dispatcher.isCommandOpen(),
               "D5 the preview outline follows the pointer's time at the press pitch",
               juce::String (preview1[0].x, 1) + ", " + juce::String (preview1[0].y, 1));

        // Leaving the gesture without adding another copy still commits the
        // one copy the press placed; cancelling restores the model.
        up (rig, pInside, pPress);
        check (rig.page.arcs.size() == 2 && rig.steps == 1,
               "D5 the preview drag commits only the copies actually placed");

        // Cancelling a stamp gesture rolls back the copies it placed.
        Rig cancel;
        cancel.addArc (1, { { 1.0, 220.0, 1.0f }, { 1.5, 330.0, 1.0f } });
        cancel.ed.setStampSettings (s);
        cancel.ed.setSelectedArc (1);
        cancel.ed.setTool (ScoreEditor::Stamp);
        const auto cp = screenAt (cancel, 0.5, 220.0);
        down (cancel, cp);
        check (cancel.page.arcs.size() == 2 && cancel.dispatcher.isCommandOpen(),
               "D5 a stamp gesture is open after the press copy");
        cancel.ed.setTool (ScoreEditor::Select);   // changing tools cancels the gesture
        check (cancel.page.arcs.size() == 1 && cancel.page.nextArcId == 2
               && cancel.steps == 0 && cancel.editsCancelled == 1
               && ! cancel.dispatcher.isCommandOpen()
               && ! ScoreTestAccess::stampPreviewShown (cancel.ed),
               "D5 cancelling a stamp gesture rolls back every copy and closes no step",
               juce::String ((int) cancel.page.arcs.size()) + " arcs");
    }

    // --- the editor normalises what it is given and keeps it view-only ------
    {
        Rig rig;
        rig.addArc (1, { { 1.0, 220.0, 1.0f }, { 2.0, 330.0, 1.0f } });
        st::StampSettings bad;
        bad.spacingMode = (st::SpacingMode) 99;
        bad.spacingSeconds = 1000.0;
        bad.spacingSteps = 0;
        bad.followPitch = true;
        bad.maxCopies = 9999;
        rig.ed.setStampSettings (bad);
        const auto got = rig.ed.getStampSettings();
        check ((int) got.spacingMode == (int) st::SpacingMode::GridSteps
               && upic::exactlyEqual (got.spacingSeconds, st::kMaxSpacingSeconds)
               && got.spacingSteps == st::kMinSpacingSteps
               && got.maxCopies == st::kMaxMaxCopies && got.followPitch
               && rig.page.arcs.size() == 1 && rig.steps == 0,
               "D5 the editor clamps the stamp settings without touching the piece");

        st::StampSettings nan;
        nan.spacingSeconds = std::numeric_limits<double>::quiet_NaN();
        rig.ed.setStampSettings (nan);
        check (upic::exactlyEqual (rig.ed.getStampSettings().spacingSeconds, 0.5),
               "D5 the editor replaces a non-finite spacing with the default");
    }

    // --- the tool-options card holds the stamp controls --------------------
    {
        ToolOptionsPopup popup;
        popup.setSize (1280, 800);

        const auto def = popup.getStampSettings();
        check (def.spacingMode == st::SpacingMode::Seconds
               && closeD (def.spacingSeconds, 0.5)
               && def.spacingSteps == 1 && ! def.followPitch && def.maxCopies == 64,
               "D5 the options card starts at the default stamp settings");

        check (popup.stampSpacingModeBox.getNumItems() == 2
               && popup.stampSpacingModeBox.getItemText (0) == "Seconds"
               && popup.stampSpacingModeBox.getItemText (1) == "Grid steps"
               && popup.stampSpacingModeBox.getName() == "toolStampSpacingModeBox"
               && popup.stampSpacingSlider.getName() == "toolStampSpacingSlider"
               && popup.stampFollowPitchToggle.getName() == "toolStampFollowPitchToggle"
               && popup.stampMaxCopiesSlider.getName() == "toolStampMaxCopiesSlider",
               "D5 the options card names and lists the stamp controls");

        const auto card = popup.cardRect();
        check (popup.stampMaxCopiesSlider.getBottom() <= popup.doneBtn.getY()
               && popup.doneBtn.getBottom() <= card.getBottom()
               && popup.stampMaxCopiesSlider.getWidth() > 0
               && popup.stampSpacingSlider.getBottom() <= popup.stampMaxCopiesSlider.getY(),
               "D5 every stamp control fits inside the tool options card",
               juce::String (popup.stampMaxCopiesSlider.getBottom()) + " vs "
                   + juce::String (popup.doneBtn.getY()));

        st::StampSettings custom;
        custom.spacingMode = st::SpacingMode::GridSteps;
        custom.spacingSeconds = 0.75;
        custom.spacingSteps = 4;
        custom.followPitch = true;
        custom.maxCopies = 20;
        popup.setStampSettings (custom);
        const auto got = popup.getStampSettings();
        check (got.spacingMode == st::SpacingMode::GridSteps
               && closeD (got.spacingSeconds, 0.75)
               && got.spacingSteps == 4 && got.followPitch && got.maxCopies == 20
               && popup.stampSpacingModeBox.getSelectedId() == 2
               && std::abs (popup.stampSpacingSlider.getValue() - 4.0) < 1e-6
               && popup.stampFollowPitchToggle.getToggleState()
               && std::abs (popup.stampMaxCopiesSlider.getValue() - 20.0) < 1e-6,
               "D5 the options card round-trips the stamp settings",
               juce::String (got.maxCopies) + " copies");

        // Switching units keeps the inactive value, so the card round-trips.
        popup.stampSpacingModeBox.setSelectedId (1, juce::sendNotificationSync);
        const auto sec = popup.getStampSettings();
        check (sec.spacingMode == st::SpacingMode::Seconds
               && closeD (sec.spacingSeconds, 0.75)
               && closeD (popup.stampSpacingSlider.getValue(), 0.75)
               && sec.spacingSteps == 4,
               "D5 switching to seconds shows the stored seconds value");
        popup.stampSpacingModeBox.setSelectedId (2, juce::sendNotificationSync);
        const auto back = popup.getStampSettings();
        check (back.spacingMode == st::SpacingMode::GridSteps
               && back.spacingSteps == 4
               && std::abs (popup.stampSpacingSlider.getValue() - 4.0) < 1e-6,
               "D5 switching back to grid steps shows the stored grid-step value");

        int changes = 0;
        popup.onSettingsChanged = [&changes] { ++changes; };
        popup.stampSpacingModeBox.setSelectedId (1, juce::sendNotificationSync);
        popup.stampSpacingSlider.setValue (1.25, juce::sendNotificationSync);
        popup.stampFollowPitchToggle.setToggleState (false, juce::sendNotificationSync);
        popup.stampFollowPitchToggle.setToggleState (true, juce::sendNotificationSync);
        popup.stampMaxCopiesSlider.setValue (12.0, juce::sendNotificationSync);
        const auto edited = popup.getStampSettings();
        check (changes >= 5 && edited.spacingMode == st::SpacingMode::Seconds
               && closeD (edited.spacingSeconds, 1.25)
               && edited.followPitch && edited.maxCopies == 12,
               "D5 editing each stamp control reports a settings change",
               juce::String (changes) + " changes");

        // D7: the snap-to-geometry row is the card's sixteenth row, and the
        // card still fits inside its pinned size.
        check (popup.snapToGeometryToggle.getName() == "toolSnapToGeometryToggle"
               && popup.snapToGeometryToggle.getButtonText() == "Snap to geometry"
               && ! popup.getSnapToGeometry(),
               "D7 the options card starts with snap to geometry off");
        check (popup.stampMaxCopiesSlider.getBottom() <= popup.snapToGeometryToggle.getY()
               && popup.snapToGeometryToggle.getBottom() <= popup.doneBtn.getY()
               && popup.doneBtn.getBottom() <= popup.cardRect().getBottom(),
               "D7 the snap-to-geometry row fits between the stamp controls and Done",
               juce::String (popup.stampMaxCopiesSlider.getBottom()) + " / "
                   + juce::String (popup.snapToGeometryToggle.getY()) + " / "
                   + juce::String (popup.doneBtn.getY()));
        popup.setSnapToGeometry (true);
        check (popup.getSnapToGeometry() && popup.snapToGeometryToggle.getToggleState(),
               "D7 the options card round-trips the snap-to-geometry toggle");
        int snapChanges = 0;
        popup.onSettingsChanged = [&snapChanges] { ++snapChanges; };
        popup.snapToGeometryToggle.setToggleState (false, juce::sendNotificationSync);
        check (! popup.getSnapToGeometry() && snapChanges == 1,
               "D7 clicking the snap-to-geometry toggle reports a settings change",
               juce::String (snapChanges) + " changes");
        popup.onSettingsChanged = nullptr;
    }
}
