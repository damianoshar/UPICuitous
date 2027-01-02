#include "../ExactValue.h"
#include <JuceHeader.h>
#include "SelfTest.h"
#include "ScoreTestAccess.h"
#include "../ScoreEditor.h"
#include "../SymmetryBrush.h"
#include "../CommandDispatcher.h"
#include "../ToolOptionsPopup.h"

#include <algorithm>
#include <cmath>
#include <vector>

//==============================================================================
// D4: symmetry and harmonic brush.
//
// The pure header (Source/SymmetryBrush.h) owns the formulas, the copy order
// and the interval list, so the suite pins them without a window: the time
// mirror and its page clamp, the pitch mirror in log2 space and its frequency
// clamp, the exact interval ratios, the resolved axes, the sorted/de-duplicated
// copies and the interval text. The editor rig then drives the shared commit
// path through real gestures: one labelled undo step for the whole set, fresh
// deterministic ids from nextArcId, overflow refused before any mutation, the
// unchanged commit path when the brush is off, and ghost previews that never
// touch the model before the gesture commits.

namespace
{
    namespace sy = upic::symmetry;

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

    bool exactPoints (const std::vector<upic::ArcPoint>& a, const std::vector<upic::ArcPoint>& b)
    {
        if (a.size() != b.size()) return false;
        for (size_t i = 0; i < a.size(); ++i)
            if (! upic::exactlyEqual (a[i].t, b[i].t) || ! upic::exactlyEqual (a[i].freq, b[i].freq) || ! upic::exactlyEqual (a[i].i, b[i].i))
                return false;
        return true;
    }

    bool sortedPoints (const std::vector<upic::ArcPoint>& pts)
    {
        for (size_t i = 1; i < pts.size(); ++i)
            if (pts[i].t < pts[i - 1].t) return false;
        return true;
    }

    // Copies carry every other field of the original arc.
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

    bool sameSpec (const sy::CopySpec& a, const sy::CopySpec& b)
    {
        return a.mirrorInTime == b.mirrorInTime && a.mirrorInPitch == b.mirrorInPitch
            && a.semitones == b.semitones;
    }

    // An independent statement of the documented copy formulas: transposition
    // (exact ratio) first, then pitch mirror (log2 space), then time mirror,
    // clamped the way the header documents.
    std::vector<upic::ArcPoint> expectedCopy (const std::vector<upic::ArcPoint>& pts,
                                              const sy::CopySpec& spec,
                                              const sy::Axis& axis,
                                              double durationSec)
    {
        const double ratio = spec.semitones != 0
            ? std::pow (2.0, (double) spec.semitones / 12.0) : 1.0;
        std::vector<upic::ArcPoint> out;
        for (const auto& p : pts)
        {
            double t = std::clamp (p.t, 0.0, durationSec);
            double f = std::clamp (p.freq, upic::kMinFreq, upic::kMaxFreq);
            if (spec.semitones != 0)
                f = std::clamp (f * ratio, upic::kMinFreq, upic::kMaxFreq);
            if (spec.mirrorInPitch)
                f = std::clamp (std::pow (2.0, 2.0 * axis.log2Freq - std::log2 (f)),
                                upic::kMinFreq, upic::kMaxFreq);
            if (spec.mirrorInTime)
                t = std::clamp (2.0 * axis.timeSec - t, 0.0, durationSec);
            out.push_back ({ t, f, p.i });
        }
        std::stable_sort (out.begin(), out.end(),
                          [] (const upic::ArcPoint& a, const upic::ArcPoint& b) { return a.t < b.t; });
        std::vector<upic::ArcPoint> kept;
        double lastT = -1.0;
        for (const auto& p : out)
        {
            if (p.t <= lastT + 0.015) continue;
            kept.push_back (p);
            lastT = p.t;
        }
        return kept;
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
}

void upic::runSymmetryChecks (upic::SelfTest& t)
{
    auto check = [&t] (bool ok, const juce::String& name, const juce::String& detail = {})
    {
        t.check (ok, name, detail);
    };

    // --- the time mirror maps every point and clamps at the page edge ------
    {
        check (upic::exactlyEqual (sy::mirrorTime (1.0, 4.0, 8.0), 7.0)
               && upic::exactlyEqual (sy::mirrorTime (3.25, 4.0, 8.0), 4.75)
               && upic::exactlyEqual (sy::mirrorTime (4.0, 4.0, 8.0), 4.0),
               "D4 the time mirror maps a point to 2*axis - t");
        check (upic::exactlyEqual (sy::mirrorTime (-1.0, 4.0, 8.0), 8.0)
               && upic::exactlyEqual (sy::mirrorTime (9.0, 4.0, 8.0), 0.0),
               "D4 the time mirror clamps at both page edges",
               juce::String (sy::mirrorTime (-1.0, 4.0, 8.0), 3) + " / "
                   + juce::String (sy::mirrorTime (9.0, 4.0, 8.0), 3));
        check (upic::exactlyEqual (sy::mirrorTime (5.0, 0.8, 8.0), 0.0),
               "D4 a dragged time axis near the start clamps the far points to zero");

        const sy::Axis axis { 4.0, 0.0 };
        const std::vector<upic::ArcPoint> pts = {
            { 1.0, 220.0, 0.2f }, { 3.0, 330.0, 0.4f }, { 6.0, 440.0, 0.6f }
        };
        const auto copy = sy::transformPoints (pts, { true, false, 0 }, axis, 8.0, 0.015);
        const std::vector<upic::ArcPoint> want = {
            { 2.0, 440.0, 0.6f }, { 5.0, 330.0, 0.4f }, { 7.0, 220.0, 0.2f }
        };
        check (samePoints (copy, want) && sortedPoints (copy),
               "D4 a time-mirrored copy maps every point and stays time-ordered");

        const std::vector<upic::ArcPoint> wide = {
            { -2.0, 220.0, 1.0f }, { 10.0, 440.0, 1.0f }
        };
        const auto clamped = sy::transformPoints (wide, { true, false, 0 }, axis, 8.0, 0.015);
        bool inPage = ! clamped.empty();
        for (const auto& p : clamped)
            inPage = inPage && p.t >= 0.0 && p.t <= 8.0;
        check (inPage && samePoints (clamped, { { 0.0, 440.0, 1.0f }, { 8.0, 220.0, 1.0f } }),
               "D4 a time-mirrored copy clamps every point into the page");
    }

    // --- the pitch mirror maps log frequency and clamps ---------------------
    {
        const double axis440 = std::log2 (440.0);
        check (closeD (sy::mirrorFreq (220.0, axis440), 880.0)
               && closeD (sy::mirrorFreq (880.0, axis440), 220.0)
               && closeD (sy::mirrorFreq (440.0, axis440), 440.0),
               "D4 the pitch mirror is the reflection about the axis in log2 space",
               juce::String (sy::mirrorFreq (220.0, axis440), 6));
        const double f = 330.0;
        check (closeD (std::log2 (sy::mirrorFreq (f, axis440)), 2.0 * axis440 - std::log2 (f)),
               "D4 the pitch mirror obeys log2(f') = 2*axisLog2 - log2(f)");
        check (upic::exactlyEqual (sy::mirrorFreq (12000.0, std::log2 (5.0)), upic::kMinFreq)
               && upic::exactlyEqual (sy::mirrorFreq (20.0, std::log2 (20000.0)), upic::kMaxFreq),
               "D4 the pitch mirror clamps to the allowed frequency range",
               juce::String (sy::mirrorFreq (12000.0, std::log2 (5.0)), 4) + " / "
                   + juce::String (sy::mirrorFreq (20.0, std::log2 (20000.0)), 2));

        const sy::Axis axis { 4.0, axis440 };
        const std::vector<upic::ArcPoint> pts = {
            { 1.0, 220.0, 0.5f }, { 3.0, 440.0, 0.75f }
        };
        const auto copy = sy::transformPoints (pts, { false, true, 0 }, axis, 8.0, 0.015);
        const std::vector<upic::ArcPoint> want = {
            { 1.0, 880.0, 0.5f }, { 3.0, 440.0, 0.75f }
        };
        check (samePoints (copy, want),
               "D4 a pitch-mirrored copy holds the times and reflects the frequencies");
    }

    // --- interval copies are exact ratios -----------------------------------
    {
        bool exact = true;
        for (int semitones : { 12, 7, -5, 19, -12, 24 })
        {
            const double f = 440.0;
            const double want = f * std::pow (2.0, (double) semitones / 12.0);
            exact = exact && upic::exactlyEqual (sy::transposeFreq (f, semitones), want);
        }
        check (exact, "D4 an interval copy is the exact ratio f * 2^(semitones/12)");
        check (upic::exactlyEqual (sy::transposeFreq (440.0, 12), 880.0)
               && upic::exactlyEqual (sy::transposeFreq (440.0, -12), 220.0)
               && upic::exactlyEqual (sy::transposeFreq (440.0, 24), 1760.0),
               "D4 octave copies are exactly double and half");
        check (upic::exactlyEqual (sy::transposeFreq (20000.0, 12), upic::kMaxFreq)
               && upic::exactlyEqual (sy::transposeFreq (0.015, -12), upic::kMinFreq),
               "D4 an interval copy clamps to the allowed frequency range");

        const sy::Axis axis { 4.0, std::log2 (440.0) };
        const std::vector<upic::ArcPoint> pts = {
            { 1.0, 220.0, 0.5f }, { 3.0, 330.0, 0.75f }
        };
        const auto copy = sy::transformPoints (pts, { false, false, 7 }, axis, 8.0, 0.015);
        bool ratios = copy.size() == pts.size();
        for (size_t i = 0; ratios && i < pts.size(); ++i)
            ratios = closeD (copy[i].t, pts[i].t)
                  && closeD (copy[i].freq, sy::transposeFreq (pts[i].freq, 7));
        check (ratios, "D4 a harmonic copy keeps the times and scales every frequency");

        const auto both = sy::transformPoints (pts, { false, true, 12 }, axis, 8.0, 0.015);
        bool order = both.size() == pts.size();
        for (size_t i = 0; order && i < pts.size(); ++i)
            order = closeD (both[i].freq, sy::mirrorFreq (pts[i].freq * 2.0, axis.log2Freq));
        check (order, "D4 a copy transposes before it mirrors in pitch");
    }

    // --- the axis resolves to the page centre or the dragged position ------
    {
        const auto centre = sy::resolveAxis (sy::SymmetrySettings{}, 8.0, 20.0, 12000.0);
        check (closeD (centre.timeSec, 4.0)
               && closeD (centre.log2Freq, 0.5 * (std::log2 (20.0) + std::log2 (12000.0))),
               "D4 the default axes sit at the page's time and log-pitch centres");

        sy::SymmetrySettings s;
        s.customAxis = true;
        s.axisTime = 0.25;
        s.axisPitch = 0.75;
        const auto custom = sy::resolveAxis (s, 8.0, 20.0, 12000.0);
        check (closeD (custom.timeSec, 2.0)
               && closeD (custom.log2Freq,
                          std::log2 (20.0) + 0.75 * (std::log2 (12000.0) - std::log2 (20.0))),
               "D4 a dragged axis resolves its fractions across the page and ambitus");

        s.axisTime = 5.0;
        s.axisPitch = -2.0;
        const auto clamped = sy::resolveAxis (s, 8.0, 20.0, 12000.0);
        check (closeD (clamped.timeSec, 8.0) && closeD (clamped.log2Freq, std::log2 (20.0)),
               "D4 a dragged axis clamps to the page's corners");

        check (sy::hasTimeMirror (sy::Mode::TimeMirror) && ! sy::hasPitchMirror (sy::Mode::TimeMirror)
               && ! sy::hasTimeMirror (sy::Mode::PitchMirror) && sy::hasPitchMirror (sy::Mode::PitchMirror)
               && sy::hasTimeMirror (sy::Mode::Both) && sy::hasPitchMirror (sy::Mode::Both)
               && ! sy::hasTimeMirror (sy::Mode::Off) && ! sy::hasPitchMirror (sy::Mode::Off),
               "D4 each symmetry mode names its mirrors");
        check (juce::String (sy::modeName (sy::Mode::Off)) == "Off"
               && juce::String (sy::modeName (sy::Mode::TimeMirror)) == "Mirror in time"
               && juce::String (sy::modeName (sy::Mode::PitchMirror)) == "Mirror in pitch"
               && juce::String (sy::modeName (sy::Mode::Both)) == "Both",
               "D4 the symmetry modes have their captions");
    }

    // --- the interval list: normalise, text, parse --------------------------
    {
        const auto norm = sy::normaliseIntervals ({ 0, 12, 7, 12, 200, -200, -5, 0 });
        check (norm == std::vector<int> ({ 12, 7, 120, -120, -5 }),
               "D4 the interval list drops zero and duplicates, keeps order and clamps to +-120",
               juce::String (sy::intervalText (norm)));

        std::vector<int> many;
        for (int i = 1; i <= 20; ++i) many.push_back (i);
        const auto capped = sy::normaliseIntervals (many);
        check (capped.size() == 16 && capped.front() == 1 && capped.back() == 16,
               "D4 the interval list is capped at sixteen entries",
               juce::String ((int) capped.size()));

        const auto parsed = sy::parseIntervals ("12, 7, -5");
        check (parsed == std::vector<int> ({ 12, 7, -5 }),
               "D4 the interval text parses signed offsets", sy::intervalText (parsed).c_str());
        const auto named = sy::parseIntervals ("Octave (+12), fifth 7, -5");
        check (named == std::vector<int> ({ 12, 7, -5 }),
               "D4 the parser finds the offsets inside preset captions",
               sy::intervalText (named).c_str());
        const auto dirty = sy::parseIntervals ("12, 0, 12, x, -5, +7");
        check (dirty == std::vector<int> ({ 12, -5, 7 }),
               "D4 the parser normalises its list",
               sy::intervalText (dirty).c_str());
        check (sy::intervalText ({ 12, 7, -5 }) == "12, 7, -5"
               && sy::intervalText ({}) == ""
               && sy::parseIntervals (sy::intervalText ({ 12, 7, -5 }))
                      == std::vector<int> ({ 12, 7, -5 }),
               "D4 the interval text round-trips the list");
    }

    // --- the copy order is deterministic ------------------------------------
    {
        sy::SymmetrySettings off;
        check (sy::copySpecs (off).empty(), "D4 with nothing on there are no copies");
        check (! sy::isActive (off) && ! sy::hasHarmonics (off),
               "D4 the default brush is off");

        sy::SymmetrySettings tm; tm.mode = sy::Mode::TimeMirror;
        const auto tmSpecs = sy::copySpecs (tm);
        check (tmSpecs.size() == 1 && sameSpec (tmSpecs[0], { true, false, 0 }),
               "D4 a time mirror makes one time-mirrored copy");

        sy::SymmetrySettings pm; pm.mode = sy::Mode::PitchMirror;
        const auto pmSpecs = sy::copySpecs (pm);
        check (pmSpecs.size() == 1 && sameSpec (pmSpecs[0], { false, true, 0 }),
               "D4 a pitch mirror makes one pitch-mirrored copy");

        sy::SymmetrySettings both; both.mode = sy::Mode::Both;
        const auto bothSpecs = sy::copySpecs (both);
        check (bothSpecs.size() == 3
               && sameSpec (bothSpecs[0], { true, false, 0 })
               && sameSpec (bothSpecs[1], { false, true, 0 })
               && sameSpec (bothSpecs[2], { true, true, 0 }),
               "D4 both mirrors make the time, pitch and double copies in that order");

        sy::SymmetrySettings harmonics; harmonics.intervals = { 12, 7 };
        const auto hSpecs = sy::copySpecs (harmonics);
        check (hSpecs.size() == 2
               && sameSpec (hSpecs[0], { false, false, 12 })
               && sameSpec (hSpecs[1], { false, false, 7 }),
               "D4 with the mirrors off the intervals make only transposed copies");

        sy::SymmetrySettings all = harmonics;
        all.mode = sy::Mode::Both;
        const auto allSpecs = sy::copySpecs (all);
        const std::vector<sy::CopySpec> wantSpecs = {
            { true, false, 0 }, { false, true, 0 }, { true, true, 0 },
            { false, false, 12 }, { true, false, 12 }, { false, true, 12 }, { true, true, 12 },
            { false, false, 7 }, { true, false, 7 }, { false, true, 7 }, { true, true, 7 }
        };
        bool order = allSpecs.size() == wantSpecs.size();
        for (size_t i = 0; order && i < wantSpecs.size(); ++i)
            order = sameSpec (allSpecs[i], wantSpecs[i]);
        check (order, "D4 each interval adds its transposed copy and its mirrors in order",
               juce::String ((int) allSpecs.size()) + " specs");
        check (sy::isActive (all) && sy::hasHarmonics (all),
               "D4 a mirror or an interval makes the brush active");
    }

    // --- transformPoints sorts, de-duplicates, clamps and may collapse ------
    {
        const sy::Axis axis { 4.0, std::log2 (440.0) };
        const std::vector<upic::ArcPoint> pts = {
            { -3.0, 0.001, 1.0f }, { 1.0, 100.0, 0.5f }, { 1.1, 200.0, 0.3f },
            { 1.15, 300.0, 0.2f }, { 2.0, 25000.0, 0.9f }
        };
        const auto kept = sy::transformPoints (pts, { false, false, 0 }, axis, 8.0, 0.25);
        const std::vector<upic::ArcPoint> want = {
            { 0.0, upic::kMinFreq, 1.0f }, { 1.0, 100.0, 0.5f },
            { 2.0, upic::kMaxFreq, 0.9f }
        };
        check (samePoints (kept, want),
               "D4 a copy clamps time and frequency, sorts and thins with the commit spacing",
               juce::String ((int) kept.size()) + " points");

        const std::vector<upic::ArcPoint> pair = {
            { 0.0, 440.0, 1.0f }, { 4.0, 880.0, 1.0f }
        };
        const auto collapsed = sy::transformPoints (pair, { true, false, 0 }, { 0.0, 0.0 }, 8.0, 0.25);
        check (collapsed.size() == 1,
               "D4 a copy that collapses to one point is left to the caller to drop",
               juce::String ((int) collapsed.size()) + " points");
    }

    // --- the tool options card edits the same settings ----------------------
    {
        ToolOptionsPopup popup;
        popup.setSize (1280, 800);
        check (popup.symmetryBox.getNumItems() == 4
               && popup.symmetryBox.getItemText (0) == "Off"
               && popup.symmetryBox.getItemText (1) == "Mirror in time"
               && popup.symmetryBox.getItemText (2) == "Mirror in pitch"
               && popup.symmetryBox.getItemText (3) == "Both",
               "D4 the options card lists the four symmetry modes");
        check (! popup.axisTimeSlider.isEnabled() && ! popup.axisPitchSlider.isEnabled(),
               "D4 the axis sliders are disabled while the axis is the page centre");

        sy::SymmetrySettings s;
        s.mode = sy::Mode::Both;
        s.customAxis = true;
        s.axisTime = 0.3;
        s.axisPitch = 0.7;
        s.intervals = { 12, -5 };
        popup.setSymmetrySettings (s);
        const auto got = popup.getSymmetrySettings();
        check (got.mode == sy::Mode::Both && got.customAxis
               && std::abs (got.axisTime - 0.3) < 1e-6
               && std::abs (got.axisPitch - 0.7) < 1e-6
               && got.intervals == std::vector<int> ({ 12, -5 })
               && popup.axisTimeSlider.isEnabled() && popup.axisPitchSlider.isEnabled()
               && popup.harmonicsEdit.getText() == "12, -5",
               "D4 the options card round-trips the symmetry and harmonic settings",
               juce::String (sy::intervalText (got.intervals).c_str()).quoted());

        const auto card = popup.cardRect();
        check (popup.harmonicsEdit.getBottom() <= popup.doneBtn.getY()
               && popup.doneBtn.getBottom() <= card.getBottom()
               && popup.harmonicsEdit.getWidth() > 0,
               "D4 every symmetry control fits inside the tool options card",
               juce::String (popup.harmonicsEdit.getBottom()) + " vs "
                   + juce::String (popup.doneBtn.getY()));

        int changes = 0;
        popup.onSettingsChanged = [&changes] { ++changes; };
        popup.symmetryBox.setSelectedId (2, juce::sendNotificationSync);
        popup.axisTimeSlider.setValue (0.4, juce::sendNotificationSync);
        popup.harmonicsEdit.setText ("12, 7", true);
        if (popup.harmonicsEdit.onTextChange != nullptr) popup.harmonicsEdit.onTextChange();
        const auto edited = popup.getSymmetrySettings();
        check (changes >= 3 && edited.mode == sy::Mode::TimeMirror
               && std::abs (edited.axisTime - 0.4) < 1e-6
               && edited.intervals == std::vector<int> ({ 12, 7 }),
               "D4 editing the symmetry controls reports a settings change",
               juce::String (changes) + " changes, " + sy::intervalText (edited.intervals).c_str());
    }

    // --- the editor normalises what it is given ------------------------------
    {
        Rig rig;
        sy::SymmetrySettings bad;
        bad.mode = (sy::Mode) 99;
        bad.customAxis = true;
        bad.axisTime = 2.0;
        bad.axisPitch = -1.0;
        bad.intervals = { 0, 12, 12, 500, -500 };
        rig.ed.setSymmetrySettings (bad);
        const auto got = rig.ed.getSymmetrySettings();
        check ((int) got.mode == (int) sy::Mode::Both
               && upic::exactlyEqual (got.axisTime, 1.0) && upic::exactlyEqual (got.axisPitch, 0.0)
               && got.intervals == std::vector<int> ({ 12, 120, -120 }),
               "D4 the editor clamps the symmetry settings it is given");

        rig.ed.setSymmetrySettings (sy::SymmetrySettings{});
        check (ScoreTestAccess::gestureLabel (rig.ed, "Draw") == "Draw",
               "D4 with the brush off the gesture keeps its own name");
        sy::SymmetrySettings tm; tm.mode = sy::Mode::TimeMirror;
        rig.ed.setSymmetrySettings (tm);
        check (ScoreTestAccess::gestureLabel (rig.ed, "Draw") == "Draw with symmetry",
               "D4 a mirror names the step 'Draw with symmetry'");
        sy::SymmetrySettings h; h.intervals = { 12 };
        rig.ed.setSymmetrySettings (h);
        check (ScoreTestAccess::gestureLabel (rig.ed, "Draw") == "Draw with harmonics",
               "D4 the interval brush alone names the step 'Draw with harmonics'");
    }

    // --- symmetry off leaves the commit path unchanged -----------------------
    std::vector<upic::ArcPoint> baselinePoints;
    {
        Rig base;
        dragLine (base, 1.0, 220.0, 3.0, 440.0);
        check (base.page.arcs.size() == 1 && base.steps == 1
               && base.lastStepLabel == "Draw a line"
               && base.page.arcs[0].id == 1 && base.page.nextArcId == 2,
               "D4 the baseline line commits one arc in one step",
               juce::String (base.lastStepLabel) + ", " + juce::String (base.steps));
        if (! base.page.arcs.empty()) baselinePoints = base.page.arcs[0].points;

        Rig off;
        off.ed.setSymmetrySettings (sy::SymmetrySettings{});
        dragLine (off, 1.0, 220.0, 3.0, 440.0);
        check (off.page.arcs.size() == 1 && off.steps == 1
               && off.lastStepLabel == "Draw a line"
               && off.page.arcs[0].id == 1 && off.page.nextArcId == 2
               && exactPoints (off.page.arcs[0].points, baselinePoints),
               "D4 with the brush off the committed arc is byte-for-byte the baseline",
               juce::String ((int) off.page.arcs.size()) + " arcs, "
                   + juce::String (off.steps) + " steps");
    }

    // --- time mirror gesture: ids, points, one undo step ---------------------
    {
        Rig rig;
        sy::SymmetrySettings s;
        s.mode = sy::Mode::TimeMirror;
        rig.ed.setSymmetrySettings (s);
        dragLine (rig, 1.0, 220.0, 3.0, 440.0);

        check (rig.page.arcs.size() == 2 && rig.steps == 1
               && rig.lastStepLabel == "Draw with symmetry"
               && rig.editsStarted == 1 && rig.editsEnded == 1 && rig.editsCancelled == 0
               && ! rig.dispatcher.isCommandOpen(),
               "D4 a mirrored line is one undo step labelled 'Draw with symmetry'",
               rig.lastStepLabel + ", " + juce::String (rig.steps) + " steps");
        auto* original = rig.arc (1);
        auto* copy = rig.arc (2);
        check (original != nullptr && copy != nullptr && rig.page.nextArcId == 3
               && rig.page.arcs.size() == 2,
               "D4 the mirrored copy gets the next fresh id from nextArcId",
               juce::String (rig.page.nextArcId));
        if (original != nullptr && copy != nullptr)
        {
            check (exactPoints (original->points, baselinePoints),
                   "D4 the original keeps the brush-off curve point for point");
            check (sameArcFields (*copy, *original),
                   "D4 the copy carries every other field of the original arc");
            const auto want = expectedCopy (original->points, { true, false, 0 },
                                            { 4.0, 0.0 }, rig.page.durationSec);
            check (samePoints (copy->points, want) && sortedPoints (copy->points),
                   "D4 every mirrored point is 2*axis - t and the copy is sorted",
                   juce::String ((int) copy->points.size()) + " vs "
                       + juce::String ((int) want.size()));
        }

        rig.undoLast();
        check (rig.page.arcs.empty() && rig.page.nextArcId == 1,
               "D4 undoing the mirrored gesture removes the whole set in one step",
               juce::String ((int) rig.page.arcs.size()) + " arcs, next "
                   + juce::String (rig.page.nextArcId));
    }

    // --- pitch mirror gesture -------------------------------------------------
    {
        Rig rig;
        sy::SymmetrySettings s;
        s.mode = sy::Mode::PitchMirror;
        rig.ed.setSymmetrySettings (s);
        dragLine (rig, 1.0, 220.0, 3.0, 440.0);

        auto* original = rig.arc (1);
        auto* copy = rig.arc (2);
        check (rig.page.arcs.size() == 2 && original != nullptr && copy != nullptr
               && rig.lastStepLabel == "Draw with symmetry"
               && rig.steps == 1 && ! rig.dispatcher.isCommandOpen(),
               "D4 a pitch-mirrored line makes one copy in one undo step",
               juce::String ((int) rig.page.arcs.size()) + " arcs");
        if (original != nullptr && copy != nullptr)
        {
            const auto axis = sy::resolveAxis (s, rig.page.durationSec,
                                               rig.page.pitchLo, rig.page.pitchHi);
            const auto want = expectedCopy (original->points, { false, true, 0 },
                                            axis, rig.page.durationSec);
            check (samePoints (copy->points, want) && sortedPoints (copy->points),
                   "D4 the pitch-mirrored copy reflects log frequency and keeps the times",
                   juce::String ((int) copy->points.size()) + " points");
        }
    }

    // --- a dragged time axis clamps the copy to the page edge ----------------
    {
        Rig rig;
        sy::SymmetrySettings s;
        s.mode = sy::Mode::TimeMirror;
        s.customAxis = true;
        s.axisTime = 0.2;                 // 1.6 s across the 8 s page
        rig.ed.setSymmetrySettings (s);
        dragLine (rig, 1.5, 220.0, 3.5, 440.0);

        auto* original = rig.arc (1);
        auto* copy = rig.arc (2);
        check (rig.page.arcs.size() == 2 && original != nullptr && copy != nullptr
               && rig.lastStepLabel == "Draw with symmetry",
               "D4 a dragged axis mirrors the line about its own position");
        if (original != nullptr && copy != nullptr)
        {
            const auto want = expectedCopy (original->points, { true, false, 0 },
                                            { 1.6, 0.0 }, rig.page.durationSec);
            bool inPage = ! copy->points.empty();
            bool touchesEdge = false;
            for (const auto& p : copy->points)
            {
                inPage = inPage && p.t >= 0.0 && p.t <= rig.page.durationSec;
                touchesEdge = touchesEdge || upic::exactlyEqual (p.t, 0.0);
            }
            check (samePoints (copy->points, want) && inPage && touchesEdge
                   && sortedPoints (copy->points),
                   "D4 a dragged axis clamps mirrored points at the page edge",
                   juce::String ((int) copy->points.size()) + " points");
        }
    }

    // --- harmonics only: ratios, label, ids, undo ----------------------------
    {
        Rig rig;
        sy::SymmetrySettings s;
        s.intervals = { 12, 7 };
        rig.ed.setSymmetrySettings (s);
        dragLine (rig, 1.0, 220.0, 3.0, 440.0);

        check (rig.page.arcs.size() == 3 && rig.steps == 1
               && rig.lastStepLabel == "Draw with harmonics"
               && rig.editsStarted == 1 && rig.editsEnded == 1
               && ! rig.dispatcher.isCommandOpen(),
               "D4 the harmonic brush makes one undo step labelled 'Draw with harmonics'",
               rig.lastStepLabel + ", " + juce::String (rig.steps) + " steps");
        auto* original = rig.arc (1);
        auto* octave = rig.arc (2);
        auto* fifth = rig.arc (3);
        check (original != nullptr && octave != nullptr && fifth != nullptr
               && rig.page.nextArcId == 4,
               "D4 every harmonic copy gets a fresh deterministic id",
               juce::String (rig.page.nextArcId));
        if (original != nullptr && octave != nullptr && fifth != nullptr)
        {
            check (exactPoints (original->points, baselinePoints),
                   "D4 the harmonic brush leaves the original curve unchanged");
            bool octaveOk = octave->points.size() == original->points.size();
            for (size_t i = 0; octaveOk && i < original->points.size(); ++i)
                octaveOk = closeD (octave->points[i].t, original->points[i].t)
                        && closeD (octave->points[i].freq, original->points[i].freq * 2.0);
            bool fifthOk = fifth->points.size() == original->points.size();
            for (size_t i = 0; fifthOk && i < original->points.size(); ++i)
            {
                const double ratio = std::pow (2.0, 7.0 / 12.0);
                fifthOk = closeD (fifth->points[i].t, original->points[i].t)
                       && closeD (fifth->points[i].freq, original->points[i].freq * ratio);
            }
            check (octaveOk && fifthOk,
                   "D4 the octave and fifth copies are the exact frequency ratios",
                   juce::String ((int) octave->points.size()) + " / "
                       + juce::String ((int) fifth->points.size()) + " points");
        }

        rig.undoLast();
        check (rig.page.arcs.empty() && rig.page.nextArcId == 1,
               "D4 undoing the harmonic gesture removes every copy in one step",
               juce::String ((int) rig.page.arcs.size()) + " arcs");
    }

    // --- both mirrors plus intervals: whole set deterministic ----------------
    {
        const std::vector<sy::CopySpec> both12_7 = {
            { true, false, 0 }, { false, true, 0 }, { true, true, 0 },
            { false, false, 12 }, { true, false, 12 }, { false, true, 12 }, { true, true, 12 },
            { false, false, 7 }, { true, false, 7 }, { false, true, 7 }, { true, true, 7 }
        };

        sy::SymmetrySettings s;
        s.mode = sy::Mode::Both;
        s.intervals = { 12, 7 };

        auto run = [&] (Rig& rig)
        {
            rig.addArc (5, { { 0.5, 200.0, 1.0f }, { 0.75, 250.0, 1.0f } });
            rig.page.nextArcId = 6;
            rig.ed.setSymmetrySettings (s);
            dragLine (rig, 1.0, 220.0, 3.0, 440.0);
        };

        Rig rig;
        run (rig);
        check (rig.page.arcs.size() == 1 + 12 && rig.page.nextArcId == 18
               && rig.steps == 1 && rig.lastStepLabel == "Draw with symmetry"
               && rig.page.arcs.front().id == 5
               && rig.arc (5) != nullptr && rig.arc (5)->points.size() == 2,
               "D4 both mirrors and two intervals add eleven copies plus the original",
               juce::String ((int) rig.page.arcs.size()) + " arcs, next "
                   + juce::String (rig.page.nextArcId));

        bool idsFresh = true;
        for (int i = 0; i < 12; ++i)
            idsFresh = idsFresh && rig.arc (6 + i) != nullptr;
        check (idsFresh && rig.arc (5) != nullptr,
               "D4 the original and every copy get consecutive fresh ids");

        auto* original = rig.arc (6);
        const sy::Axis axis = sy::resolveAxis (s, rig.page.durationSec,
                                               rig.page.pitchLo, rig.page.pitchHi);
        bool copiesOk = original != nullptr && both12_7.size() == 11;
        if (original != nullptr)
        {
            for (size_t k = 0; copiesOk && k < both12_7.size(); ++k)
            {
                auto* c = rig.arc (7 + (int) k);
                if (c == nullptr) { copiesOk = false; break; }
                const auto want = expectedCopy (original->points, both12_7[k],
                                                axis, rig.page.durationSec);
                copiesOk = samePoints (c->points, want) && sortedPoints (c->points)
                        && sameArcFields (*c, *original);
            }
        }
        check (copiesOk,
               "D4 every copy follows the deterministic mirror/interval order and formulas");

        // the same gesture in a fresh rig produces the same ids and the same points
        Rig again;
        run (again);
        bool deterministic = again.page.arcs.size() == rig.page.arcs.size()
                          && again.page.nextArcId == rig.page.nextArcId;
        for (size_t i = 0; deterministic && i < rig.page.arcs.size(); ++i)
            deterministic = again.page.arcs[i].id == rig.page.arcs[i].id
                         && exactPoints (again.page.arcs[i].points, rig.page.arcs[i].points);
        check (deterministic,
               "D4 repeating the gesture assigns the same ids and the same points",
               juce::String ((int) again.page.arcs.size()) + " arcs");

        rig.undoLast();
        check (rig.page.arcs.size() == 1 && rig.page.arcs.front().id == 5
               && rig.page.nextArcId == 6 && rig.undoModels.empty(),
               "D4 one undo removes the whole twelve-arc set and restores the page",
               juce::String ((int) rig.page.arcs.size()) + " arcs, next "
                   + juce::String (rig.page.nextArcId));
    }

    // --- overflow refuses the whole gesture before any mutation --------------
    {
        Rig rig;
        upic::Arc filler;
        filler.id = 1;
        filler.mode = 0;
        filler.waveformId = 7;
        filler.points = { { 0.5, 200.0, 1.0f }, { 0.75, 210.0, 1.0f } };
        rig.page.arcs.assign ((size_t) upic::limits::kMaxArcsPerPage - 1, filler);
        rig.page.nextArcId = 2;

        sy::SymmetrySettings s;
        s.mode = sy::Mode::TimeMirror;
        rig.ed.setSymmetrySettings (s);
        dragLine (rig, 1.0, 220.0, 3.0, 440.0);

        check ((int) rig.page.arcs.size() == upic::limits::kMaxArcsPerPage - 1
               && rig.page.nextArcId == 2
               && rig.page.arcs.back().id == 1
               && rig.steps == 0 && rig.undoModels.empty()
               && rig.editsCancelled == 1 && rig.editsEnded == 0
               && ! rig.dispatcher.isCommandOpen()
               && rig.ed.getSelectedArc() == -1,
               "D4 a gesture whose copies overflow the arc cap adds nothing and changes nothing",
               juce::String ((int) rig.page.arcs.size()) + " arcs, next "
                   + juce::String (rig.page.nextArcId) + ", " + juce::String (rig.steps)
                   + " steps");
        check (rig.lastNotice.contains ("limit"),
               "D4 the refused overflow says why", rig.lastNotice);

        // the exact fit still commits: two free slots take the original and its copy
        Rig exact;
        exact.page.arcs.assign ((size_t) upic::limits::kMaxArcsPerPage - 2, filler);
        exact.page.nextArcId = 2;
        exact.ed.setSymmetrySettings (s);
        dragLine (exact, 1.0, 220.0, 3.0, 440.0);
        check ((int) exact.page.arcs.size() == upic::limits::kMaxArcsPerPage
               && exact.arc (2) != nullptr && exact.arc (3) != nullptr
               && exact.page.nextArcId == 4 && exact.steps == 1,
               "D4 a gesture that exactly fills the arc cap commits every arc",
               juce::String ((int) exact.page.arcs.size()) + " arcs, next "
                   + juce::String (exact.page.nextArcId));
    }

    // --- ghost previews never change the committed model ---------------------
    {
        Rig rig;
        rig.ed.setSnap (false);
        rig.ed.setTool (ScoreEditor::Line);
        sy::SymmetrySettings s;
        s.mode = sy::Mode::TimeMirror;
        rig.ed.setSymmetrySettings (s);

        const auto p0 = screenAt (rig, 1.0, 220.0);
        const auto p1 = screenAt (rig, 3.0, 440.0);
        down (rig, p0);
        drag (rig, p1, p0);

        const auto ghosts = ScoreTestAccess::symmetryGhosts (rig.ed);
        bool timeAxis = false, pitchAxis = false;
        ScoreTestAccess::symmetryAxesShown (rig.ed, timeAxis, pitchAxis);
        check (ghosts.size() == 1 && ghosts[0].size() == 2,
               "D4 a mirrored line in progress shows one ghost copy",
               juce::String ((int) ghosts.size()) + " ghosts");
        if (ghosts.size() == 1 && ghosts[0].size() == 2)
        {
            const juce::Point<float> e0 (rig.ed.timeToX (2.0 * 4.0 - rig.ed.xToTime (p0.x)), p0.y);
            const juce::Point<float> e1 (rig.ed.timeToX (2.0 * 4.0 - rig.ed.xToTime (p1.x)), p1.y);
            const bool first = ghosts[0][0].getDistanceFrom (e1) < 0.05f;
            const bool second = ghosts[0][1].getDistanceFrom (e0) < 0.05f;
            check (first && second,
                   "D4 the ghost preview is the mirrored curve in screen coordinates",
                   ghosts[0][0].toString() + " / " + ghosts[0][1].toString());
        }
        check (timeAxis && ! pitchAxis,
               "D4 the time mirror shows its vertical axis while it is on");
        check (rig.page.arcs.empty() && rig.page.nextArcId == 1
               && rig.steps == 0 && rig.dispatcher.isCommandOpen(),
               "D4 the ghost preview does not touch the model before the release",
               juce::String ((int) rig.page.arcs.size()) + " arcs, "
                   + juce::String (rig.steps) + " steps");

        up (rig, p1, p0);
        check (rig.page.arcs.size() == 2 && rig.steps == 1
               && rig.lastStepLabel == "Draw with symmetry"
               && ScoreTestAccess::symmetryGhostCount (rig.ed) == 0,
               "D4 the release commits the set and clears the ghost preview",
               juce::String ((int) rig.page.arcs.size()) + " arcs");

        // both mirrors show both axes and three ghost copies; harmonics only
        // shows no axis and one copy.
        Rig both;
        both.ed.setSnap (false);
        both.ed.setTool (ScoreEditor::Line);
        sy::SymmetrySettings bs;
        bs.mode = sy::Mode::Both;
        both.ed.setSymmetrySettings (bs);
        const auto q0 = screenAt (both, 1.0, 220.0);
        const auto q1 = screenAt (both, 3.0, 440.0);
        down (both, q0);
        drag (both, q1, q0);
        bool bothTime = false, bothPitch = false;
        ScoreTestAccess::symmetryAxesShown (both.ed, bothTime, bothPitch);
        check (ScoreTestAccess::symmetryGhostCount (both.ed) == 3
               && bothTime && bothPitch && both.page.arcs.empty() && both.steps == 0,
               "D4 both mirrors preview three ghosts and both axes without mutating the page",
               juce::String (ScoreTestAccess::symmetryGhostCount (both.ed)) + " ghosts");
        up (both, q1, q0);
        check (both.page.arcs.size() == 4 && both.steps == 1
               && both.lastStepLabel == "Draw with symmetry",
               "D4 the both-mirrors gesture commits the original and three copies",
               juce::String ((int) both.page.arcs.size()) + " arcs");

        Rig harm;
        harm.ed.setSnap (false);
        harm.ed.setTool (ScoreEditor::Line);
        sy::SymmetrySettings hs;
        hs.intervals = { 12 };
        harm.ed.setSymmetrySettings (hs);
        const auto h0 = screenAt (harm, 1.0, 220.0);
        const auto h1 = screenAt (harm, 3.0, 440.0);
        down (harm, h0);
        drag (harm, h1, h0);
        bool hTime = false, hPitch = false;
        ScoreTestAccess::symmetryAxesShown (harm.ed, hTime, hPitch);
        check (ScoreTestAccess::symmetryGhostCount (harm.ed) == 1
               && ! hTime && ! hPitch && harm.page.arcs.empty() && harm.steps == 0,
               "D4 a harmonic copy alone previews one ghost and no axis",
               juce::String (ScoreTestAccess::symmetryGhostCount (harm.ed)) + " ghosts");
        up (harm, h1, h0);
        check (harm.page.arcs.size() == 2 && harm.steps == 1
               && harm.lastStepLabel == "Draw with harmonics",
               "D4 the harmonic gesture commits the original and its copy",
               juce::String ((int) harm.page.arcs.size()) + " arcs");
    }

    // --- the shape preview also shows the ghosts before it commits -----------
    {
        Rig rig;
        rig.ed.setSnap (false);
        rig.ed.setTool (ScoreEditor::Shape);
        upic::draw_shapes::ShapeSettings ss;
        ss.kind = upic::draw_shapes::Kind::Sine;
        rig.ed.setShapeSettings (ss);
        sy::SymmetrySettings s;
        s.mode = sy::Mode::Both;
        rig.ed.setSymmetrySettings (s);

        const juce::Point<float> p0 (100.0f, 100.0f);
        const juce::Point<float> p1 (500.0f, 300.0f);
        down (rig, p0);
        drag (rig, p1, p0);
        check (ScoreTestAccess::symmetryGhostCount (rig.ed) == 3
               && rig.page.arcs.empty() && rig.steps == 0
               && rig.dispatcher.isCommandOpen(),
               "D4 the shape in progress previews its symmetry ghosts and touches nothing",
               juce::String (ScoreTestAccess::symmetryGhostCount (rig.ed)) + " ghosts");
        up (rig, p1, p0);
        check (rig.page.arcs.size() == 4 && rig.steps == 1
               && rig.lastStepLabel == "Draw with symmetry"
               && ScoreTestAccess::symmetryGhostCount (rig.ed) == 0,
               "D4 the shape release commits the original and its mirrors as one step",
               juce::String ((int) rig.page.arcs.size()) + " arcs");
    }
}
