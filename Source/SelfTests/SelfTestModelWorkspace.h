#pragma once

//==============================================================================
// The model's workspace checks (R8.2).
//
// The WP9 curve, the Convert As commands and the multi-page workspace.
//
// The checks are unchanged; the split only groups them by subsystem.
// SelfTestModel.cpp stays the one translation unit the Android source list
// names, so the split is header-only.

#include "HostTestAccess.h"
#include "../ExactValue.h"
#include <JuceHeader.h>
#include "SelfTest.h"
#include "SelfTestAccess.h"
#include "SelfTestPageAccess.h"
#include "../MainComponent.h"
#include "../AllocCounter.h"
#include "../LibraryRepository.h"
#include "../ArcCodec.h"
#include "../ArcGeometry.h"
#include "../GraphicalCurve.h"
#include "../PageCodec.h"
#include "../PerformanceCodec.h"
#include "../SieveCodec.h"
#include "../WaveformCodec.h"

#include <set>


//==============================================================================
// WP9: the generalized curve.
//
// The curve is the SHAPE, separated from what it means: the x axis says
// what a position is (a position, a time, a pitch) and the y is always a
// height. These checks drive the converters in GraphicalCurve.h directly.
void upic::runWP9CurveChecks (upic::SelfTest& t)
{
    auto check = [&t] (bool ok, const juce::String& name, const juce::String& detail = {})
    {
        t.check (ok, name, detail);
    };

    // the frame: a 30 s page with the default ambitus
    upic::ArcFrame frame { 30.0, upic::kDefaultPitchLo, upic::kDefaultPitchHi };
    upic::CurveSpace space;
    space.seconds = 30.0;
    space.loHz = upic::kDefaultPitchLo;
    space.hiHz = upic::kDefaultPitchHi;

    // --- the curve itself ---------------------------------------------------
    {
        // the points are sorted, and a point that is not finite is dropped
        auto c = upic::makeCurve (upic::GraphicalCurve::Domain::Normalised,
                                  { { 0.5, 0.25 }, { 0.1, 0.75 },
                                    { std::nan ("") , 0.5 }, { 0.9, std::nan ("") } });
        check (c.size() == 2,
               "WP9 a curve drops the points that are not finite",
               juce::String (c.size()));
        check (c.points.size() == 2 && upic::exactlyEqual (c.points[0].x, 0.1) && upic::exactlyEqual (c.points[1].x, 0.5),
               "WP9 a curve's points are sorted by x");
        check (c.domainName() == "normalised",
               "WP9 a curve says what its x axis means",
               c.domainName());
    }

    // --- the height between and outside the points ---------------------------
    {
        auto c = upic::makeCurve (upic::GraphicalCurve::Domain::Normalised,
                                  { { 0.0, 0.0 }, { 1.0, 1.0 } });
        check (std::abs (c.valueAt (0.5) - 0.5) < 1e-9,
               "WP9 the height between two points is linear",
               juce::String (c.valueAt (0.5), 4));
        check (std::abs (c.valueAt (-1.0) - 0.0) < 1e-9
               && std::abs (c.valueAt (2.0) - 1.0) < 1e-9,
               "WP9 outside a curve the edge heights are held");
        check (std::abs (c.normalised().valueAt (0.25) - 0.25) < 1e-9,
               "WP9 the normalised curve keeps the shape");
    }

    // --- the arc: the shape on the page --------------------------------------
    {
        upic::Arc a;
        a.id = 1;
        a.points = { { 0.0, 100.0 }, { 15.0, 400.0 }, { 30.0, 1600.0 } };
        const auto c = upic::arcToCurve (a, frame);
        check (c.size() == 3,
               "WP9 an arc becomes a curve with a point per arc point",
               juce::String (c.size()));
        check (std::abs (c.points[0].x - 0.0) < 1e-9
               && std::abs (c.points[1].x - 0.5) < 1e-9,
               "WP9 the arc's curve carries the page's time axis",
               juce::String (c.points[1].x, 4));
        check (std::abs (c.points[0].y - frame.normY (100.0)) < 1e-9
               && std::abs (c.points[2].y - frame.normY (1600.0)) < 1e-9,
               "WP9 the arc's curve carries the page's pitch axis");

        // the round trip: the arc comes back
        const auto back = upic::curveToArc (c, frame);
        bool same = back.points.size() == a.points.size();
        for (size_t i = 0; same && i < back.points.size(); ++i)
            same = std::abs (back.points[i].t - a.points[i].t) < 1e-6
                && std::abs (back.points[i].freq - a.points[i].freq) < 1e-6 * a.points[i].freq;
        check (same,
               "WP9 the arc comes back from the curve",
               juce::String (back.points.size()) + " points");
    }

    // --- the arc's curve is clamped on the way back ---------------------------
    {
        auto c = upic::makeCurve (upic::GraphicalCurve::Domain::Normalised,
                                  { { -0.5, -1.0 }, { 1.5, 2.0 } });
        const auto back = upic::curveToArc (c, frame);
        check (back.points.size() == 2
               && back.points[0].t >= 0.0 && back.points[1].t <= frame.duration + 1e-9,
               "WP9 a curve turned back into an arc stays on the page",
               juce::String (back.points[0].t, 3) + " .. " + juce::String (back.points[1].t, 3));
        check (back.points[0].freq >= upic::kMinFreq
               && back.points[1].freq <= upic::kMaxFreq,
               "WP9 a curve turned back into an arc stays in the model's range",
               juce::String (back.points[0].freq, 3) + " .. " + juce::String (back.points[1].freq, 3));
    }

    // --- the wavetable --------------------------------------------------------
    {
        // a sine wave of 64 samples
        std::vector<float> wave (64);
        for (size_t i = 0; i < wave.size(); ++i)
            wave[i] = (float) std::sin (2.0 * juce::MathConstants<double>::pi * (double) i / 64.0);

        const auto c = upic::waveformToCurve (wave);
        check (c.size() == 64,
               "WP9 a wavetable becomes a curve with a point per sample",
               juce::String (c.size()));
        check (std::abs (c.valueAt (0.0) - 0.5) < 1e-6,
               "WP9 the wavetable's curve starts at the wave's middle",
               juce::String (c.valueAt (0.0), 4));
        check (std::abs (c.valueAt (16.0 / 63.0) - 1.0) < 1e-6,
               "WP9 the wavetable's curve reaches the wave's top",
               juce::String (c.valueAt (16.0 / 63.0), 4));

        // the round trip: the samples come back
        const auto back = upic::curveToWaveform (c, 64);
        double worst = 0.0;
        for (size_t i = 0; i < wave.size() && i < back.size(); ++i)
            worst = juce::jmax (worst, (double) std::abs (back[i] - wave[i]));
        check (back.size() == 64 && worst < 1.0e-4,
               "WP9 the samples come back from the curve",
               juce::String (worst, 6));
        check (upic::curveToWaveform (c, 32).size() == 32,
               "WP9 the curve is resampled to the wave's size");
    }

    // --- a flat wave stays flat ----------------------------------------------
    {
        std::vector<float> flat (16, -1.0f);
        const auto c = upic::waveformToCurve (flat);
        const auto back = upic::curveToWaveform (c, 16);
        bool same = true;
        for (auto s : back) if (std::abs (s + 1.0f) > 1.0e-5f) same = false;
        check (same, "WP9 a flat wave comes back flat");
    }

    // --- the envelope ----------------------------------------------------------
    {
        upic::Envelope e;
        e.points = { { 0.0f, 0.0f }, { 0.5f, 1.0f }, { 1.0f, 0.25f } };
        const auto c = upic::envelopeToCurve (e);
        check (c.size() == 3,
               "WP9 an envelope becomes a curve with a point per envelope point",
               juce::String (c.size()));
        check (std::abs (c.points[1].x - 0.5) < 1e-9 && std::abs (c.points[1].y - 1.0) < 1e-9,
               "WP9 the envelope's curve carries the envelope's points");

        const auto back = upic::curveToEnvelope (c);
        bool same = back.points.size() == e.points.size();
        for (size_t i = 0; same && i < back.points.size(); ++i)
            same = std::abs (back.points[i].x - e.points[i].x) < 1e-6f
                && std::abs (back.points[i].y - e.points[i].y) < 1e-6f;
        check (same,
               "WP9 the envelope comes back from the curve",
               juce::String (back.points.size()) + " points");
    }

    // --- the frequency table ----------------------------------------------------
    {
        upic::CurveSpace tableSpace;
        tableSpace.loHz = 100.0;
        tableSpace.hiHz = 1600.0;
        std::vector<upic::TablePoint> table { { 0.0f, (float) std::log2 (100.0) },
                                               { 1.0f, (float) std::log2 (1600.0) } };
        const auto c = upic::tableToCurve (table, tableSpace);
        check (std::abs (c.points[0].y - 0.0) < 1e-5 && std::abs (c.points[1].y - 1.0) < 1e-5,
               "WP9 the table's curve carries the ambitus",
               juce::String (c.points[0].y, 4) + " .. " + juce::String (c.points[1].y, 4));

        const auto back = upic::curveToTable (c, tableSpace);
        bool same = back.size() == table.size();
        for (size_t i = 0; same && i < back.size(); ++i)
            same = std::abs (back[i].x - table[i].x) < 1e-5f
                && std::abs (back[i].log2Hz - table[i].log2Hz) < 1e-4f;
        check (same,
               "WP9 the table comes back from the curve",
               juce::String (back.size()) + " points");
    }

    // --- between the coordinate systems -------------------------------------------
    {
        auto c = upic::makeCurve (upic::GraphicalCurve::Domain::Normalised,
                                  { { 0.0, 0.0 }, { 0.5, 0.5 }, { 1.0, 1.0 } });

        upic::GraphicalCurve secondsCurve;
        const bool ok1 = upic::rescaleDomain (c, upic::GraphicalCurve::Domain::Seconds, space, secondsCurve);
        check (ok1 && secondsCurve.domain == upic::GraphicalCurve::Domain::Seconds
               && std::abs (secondsCurve.points[1].x - 15.0) < 1e-9,
               "WP9 a normalised curve becomes a curve over the seconds",
               juce::String (secondsCurve.points[1].x, 4));

        upic::GraphicalCurve backCurve;
        const bool ok2 = upic::rescaleDomain (secondsCurve, upic::GraphicalCurve::Domain::Normalised,
                                              space, backCurve);
        check (ok2 && std::abs (backCurve.points[1].x - 0.5) < 1e-9,
               "WP9 a curve over the seconds comes back to the positions",
               juce::String (backCurve.points[1].x, 4));

        upic::GraphicalCurve pitchCurve;
        const bool ok3 = upic::rescaleDomain (c, upic::GraphicalCurve::Domain::LogHz, space, pitchCurve);
        check (ok3 && std::abs (pitchCurve.points[0].x - std::log2 (space.loHz)) < 1e-9
               && std::abs (pitchCurve.points[2].x - std::log2 (space.hiHz)) < 1e-9,
               "WP9 a normalised curve becomes a curve over the ambitus",
               juce::String (pitchCurve.points[2].x, 4));

        // a span of zero is not a conversion
        upic::CurveSpace noSpan;
        noSpan.seconds = 0.0;
        upic::GraphicalCurve refused;
        const bool ok4 = upic::rescaleDomain (c, upic::GraphicalCurve::Domain::Seconds, noSpan, refused);
        check (! ok4 && refused.size() == c.size(),
               "WP9 a conversion with no span is refused and changes nothing");
    }

    // --- the empty curve ----------------------------------------------------------
    {
        upic::GraphicalCurve empty;
        const auto wave = upic::curveToWaveform (empty, 64);
        bool flat = wave.size() == 64;
        for (auto s : wave) if (std::abs (s) > 1.0e-6f) flat = false;
        check (flat, "WP9 an empty curve makes a flat wave");
        check (upic::curveToEnvelope (empty).points.size() == 2,
               "WP9 an empty curve makes the flat envelope");
        check (upic::curveToTable (empty, space).empty(),
               "WP9 an empty curve makes no table");
    }

    // --- the resampler ------------------------------------------------------------
    {
        auto c = upic::makeCurve (upic::GraphicalCurve::Domain::Normalised,
                                  { { 0.0, 0.0 }, { 1.0, 1.0 } });
        const auto r = upic::resampleCurve (c, 5);
        check (r.size() == 5 && std::abs (r.points[0].x - 0.0) < 1e-9
               && std::abs (r.points[4].x - 1.0) < 1e-9
               && std::abs (r.points[2].y - 0.5) < 1e-9,
               "WP9 a curve can be read at another resolution",
               juce::String (r.size()) + " points");
        const auto one = upic::resampleCurve (c, 1);
        check (one.size() == c.size(),
               "WP9 a curve with no width keeps its points");
    }
}

//==============================================================================
// WP9: the Convert As commands.
//
// A shape becomes another kind of object - a wavetable, an envelope, a
// frequency table - as a NEW object: the one that was there keeps its
// meaning, and the new one is a separate thing in its own place.
void upic::runWP9ConvertChecks (upic::SelfTest& t)
{
    auto check = [&t] (bool ok, const juce::String& name, const juce::String& detail = {})
    {
        t.check (ok, name, detail);
    };

    auto mcHolder = std::make_unique<MainComponent> (true);
    auto& mc = *mcHolder;
    mc.setSize (1280, 800);
    const juce::String json =
        R"({"pages":[{"duration":10.0,"arcs":[)"
        R"({"id":1,"points":[{"t":1,"f":220},{"t":3,"f":440}]},)"
        R"({"id":2,"points":[{"t":2,"f":330},{"t":4,"f":660}]}]}]})";
    check (mc.loadFromVar (juce::JSON::parse (json)),
           "WP9 the piece with two arcs loads");

    SelfTestAccess::selectArcsAndSync (mc, { 1 });
    const auto arcBefore = upic::selftest::arcPoints (mc, 1);

    // --- the selection as a wavetable -------------------------------------------
    {
        const int wavesBefore = (int) SelfTestAccess::waveforms (mc).size();
        const int envsBefore = (int) SelfTestAccess::envelopes (mc).size();
        const int depthBefore = mc.undoDepth();

        check (SelfTestAccess::convertAs (mc, MainComponent::convertSelectionAsWaveform),
               "WP9 the selection becomes a wavetable");
        check ((int) SelfTestAccess::waveforms (mc).size() == wavesBefore + 1,
               "WP9 the conversion makes a NEW wavetable",
               juce::String ((int) SelfTestAccess::waveforms (mc).size() - wavesBefore));
        check ((int) SelfTestAccess::envelopes (mc).size() == envsBefore,
               "WP9 the conversion leaves the envelope bank alone");
        check (upic::selftest::arcPoints (mc, 1) == arcBefore,
               "WP9 the arc stays the arc");

        // the new wavetable's shape is the selection's shape (the arc rises)
        const int id = SelfTestAccess::document (mc).selection().wave;
        const float first = SelfTestAccess::waveformSample (mc, id, 0);
        const float last = SelfTestAccess::waveformSample (mc, id, upic::kWaveSize - 1);
        check (last > first,
               "WP9 the new wavetable carries the selection's shape",
               juce::String (first, 3) + " -> " + juce::String (last, 3));

        check (mc.undoDepth() == depthBefore + 1,
               "WP9 the conversion is one undo step",
               juce::String (mc.undoDepth() - depthBefore));

        mc.undo();
        check ((int) SelfTestAccess::waveforms (mc).size() == wavesBefore,
               "WP9 the undo takes the new wavetable away");
        check (mc.undoDepth() == depthBefore,
               "WP9 the undo takes the step back");
    }

    // --- the selection as an envelope --------------------------------------------
    {
        // the undo above took the selection with it (the selection is not
        // part of the piece), so the arc is selected again
        SelfTestAccess::selectArcsAndSync (mc, { 1 });
        const int envsBefore = (int) SelfTestAccess::envelopes (mc).size();
        const int depthBefore = mc.undoDepth();

        check (SelfTestAccess::convertAs (mc, MainComponent::convertSelectionAsEnvelope),
               "WP9 the selection becomes an envelope");
        check ((int) SelfTestAccess::envelopes (mc).size() == envsBefore + 1,
               "WP9 the conversion makes a NEW envelope",
               juce::String ((int) SelfTestAccess::envelopes (mc).size() - envsBefore));
        check (upic::selftest::arcPoints (mc, 1) == arcBefore,
               "WP9 the arc stays the arc");

        const auto pts = SelfTestAccess::envelopePoints (mc, (int) SelfTestAccess::envelopes (mc).size() - 1);
        check (pts.size() >= 2 && pts.front().x <= 1.0e-6f
               && pts.back().x >= 1.0f - 1.0e-6f,
               "WP9 the new envelope covers the unit axis",
               juce::String (pts.size()) + " points");
        check (pts.size() >= 2 && pts.back().y > pts.front().y,
               "WP9 the new envelope carries the selection's shape",
               juce::String (pts.front().y, 3) + " -> " + juce::String (pts.back().y, 3));
        check ((int) pts.size() <= upic::limits::kMaxPointsPerEnvelope,
               "WP9 the new envelope respects the point limit",
               juce::String (pts.size()));

        check (mc.undoDepth() == depthBefore + 1,
               "WP9 the envelope conversion is one undo step",
               juce::String (mc.undoDepth() - depthBefore));
        mc.undo();
        check ((int) SelfTestAccess::envelopes (mc).size() == envsBefore,
               "WP9 the undo takes the new envelope away");
    }

    // --- the selection as a frequency table ---------------------------------------
    {
        SelfTestAccess::selectArcsAndSync (mc, { 1 });
        const int depthBefore = mc.undoDepth();
        check (SelfTestAccess::convertAs (mc, MainComponent::convertSelectionAsTable),
               "WP9 the selection becomes a frequency table");
        check (SelfTestAccess::convertedTableSpace (mc) == 0,
               "WP9 the table went to the space the arc is played in",
               juce::String (SelfTestAccess::convertedTableSpace (mc)));
        check (HostTestAccess::page (mc).spaceDefs[(size_t) (0)].editable,
               "WP9 the space's table is drawn now");

        const auto table = upic::selftest::spaceTable (mc, 0);
        check (table.size() == 2,
               "WP9 the table has the selection's points",
               juce::String (table.size()));
        const bool follows = table.size() == 2
                          && std::abs (table[0].x - 0.1f) < 1.0e-4f
                          && std::abs (table[1].x - 0.3f) < 1.0e-4f
                          && std::abs ((double) table[0].log2Hz - std::log2 (220.0)) < 0.01
                          && std::abs ((double) table[1].log2Hz - std::log2 (440.0)) < 0.01;
        check (follows,
               "WP9 the table follows the drawing",
               juce::String (table.size()) + " points");
        check (upic::selftest::arcPoints (mc, 1) == arcBefore,
               "WP9 the arc stays the arc");

        check (mc.undoDepth() == depthBefore + 1,
               "WP9 the table conversion is one undo step",
               juce::String (mc.undoDepth() - depthBefore));
        mc.undo();
        check (! HostTestAccess::page (mc).spaceDefs[(size_t) (0)].editable,
               "WP9 the undo takes the drawn table away");
    }

    // --- the wavetable as an envelope ---------------------------------------------
    {
        SelfTestAccess::selectWaveform (mc, 0);       // the sine wave
        const float sampleBefore = SelfTestAccess::waveformSample (mc, 0, 10);
        const int wavesBefore = (int) SelfTestAccess::waveforms (mc).size();
        const int envsBefore = (int) SelfTestAccess::envelopes (mc).size();

        check (SelfTestAccess::convertAs (mc, MainComponent::convertWaveAsEnvelope),
               "WP9 the wavetable becomes an envelope");
        check ((int) SelfTestAccess::envelopes (mc).size() == envsBefore + 1,
               "WP9 the conversion makes a NEW envelope",
               juce::String ((int) SelfTestAccess::envelopes (mc).size() - envsBefore));
        check ((int) SelfTestAccess::waveforms (mc).size() == wavesBefore,
               "WP9 the conversion leaves the wavetable bank alone");
        check (upic::exactlyEqual (SelfTestAccess::waveformSample (mc, 0, 10), sampleBefore),
               "WP9 the wavetable stays the wavetable");
    }

    // --- the envelope as a wavetable ----------------------------------------------
    {
        SelfTestAccess::selectEnvelope (mc, 0);       // the flat envelope
        const auto ptsBefore = SelfTestAccess::envelopePoints (mc, 0);
        const int wavesBefore = (int) SelfTestAccess::waveforms (mc).size();
        const int envsBefore = (int) SelfTestAccess::envelopes (mc).size();

        check (SelfTestAccess::convertAs (mc, MainComponent::convertEnvAsWaveform),
               "WP9 the envelope becomes a wavetable");
        check ((int) SelfTestAccess::waveforms (mc).size() == wavesBefore + 1,
               "WP9 the conversion makes a NEW wavetable",
               juce::String ((int) SelfTestAccess::waveforms (mc).size() - wavesBefore));
        check ((int) SelfTestAccess::envelopes (mc).size() == envsBefore,
               "WP9 the conversion leaves the envelope bank alone");

        // the envelope's own points are untouched
        const auto ptsAfter = SelfTestAccess::envelopePoints (mc, 0);
        bool same = ptsAfter.size() == ptsBefore.size();
        for (size_t i = 0; same && i < ptsAfter.size(); ++i)
            same = upic::exactlyEqual (ptsAfter[i].x, ptsBefore[i].x) && upic::exactlyEqual (ptsAfter[i].y, ptsBefore[i].y);
        check (same, "WP9 the envelope stays the envelope");
    }

    // --- a refusal ------------------------------------------------------------------
    {
        SelfTestAccess::selectArcsAndSync (mc, {});
        const int wavesBefore = (int) SelfTestAccess::waveforms (mc).size();
        const int envsBefore = (int) SelfTestAccess::envelopes (mc).size();
        const int depthBefore = mc.undoDepth();

        check (! SelfTestAccess::convertAs (mc, MainComponent::convertSelectionAsWaveform),
               "WP9 the command refuses when nothing is selected");
        check (SelfTestAccess::flashMessage (mc).contains ("select an arc"),
               "WP9 the refusal says what to do",
               SelfTestAccess::flashMessage (mc));
        check ((int) SelfTestAccess::waveforms (mc).size() == wavesBefore
               && (int) SelfTestAccess::envelopes (mc).size() == envsBefore,
               "WP9 a refused command changes nothing");
        check (mc.undoDepth() == depthBefore,
               "WP9 a refused command adds no undo step");
    }

    // --- the menu ---------------------------------------------------------------------
    {
        juce::PopupMenu m;
        mc.fillConvertMenu (m, 300);
        check (m.getNumItems() >= 5,
               "WP9 the convert menu can be built",
               juce::String (m.getNumItems()) + " items");
    }
}

//==============================================================================
// WP9: the multi-page workspace.
//
// Two canvases, two pages, one transport: the canvases edit their own pages
// without talking over each other, and the layout travels with the piece.
void upic::runWP9WorkspaceChecks (upic::SelfTest& t)
{
    auto check = [&t] (bool ok, const juce::String& name, const juce::String& detail = {})
    {
        t.check (ok, name, detail);
    };

    const juce::String twoPages =
        R"({"pages":[)"
        R"({"duration":10.0,"arcs":[{"id":1,"points":[{"t":1,"f":220},{"t":3,"f":440}]}]},)"
        R"({"duration":10.0,"arcs":[{"id":1,"points":[{"t":2,"f":330},{"t":4,"f":660}]}]}]})";

    auto mcHolder = std::make_unique<MainComponent> (true);
    auto& mc = *mcHolder;
    mc.setSize (1280, 800);
    check (mc.loadFromVar (juce::JSON::parse (twoPages)),
           "WP9 the piece with two pages loads");
    check (SelfTestAccess::pageCount (mc) == 2,
           "WP9 the piece has two pages",
           juce::String (SelfTestAccess::pageCount (mc)));

    // --- the workspace opens ----------------------------------------------------
    const int pageBefore = SelfTestAccess::currentPage (mc);
    check (mc.setWorkspaceOpen (true),
           "WP9 the workspace opens");
    check (SelfTestAccess::workspaceOpen (mc),
           "WP9 the workspace is open");
    check (SelfTestAccess::workspaceCanvasCount (mc) == 2,
           "WP9 the workspace shows the two pages",
           juce::String (SelfTestAccess::workspaceCanvasCount (mc)));
    check (SelfTestAccess::workspacePageForCanvas (mc, 0) == 0
           && SelfTestAccess::workspacePageForCanvas (mc, 1) == 1,
           "WP9 every canvas shows its own page",
           juce::String (SelfTestAccess::workspacePageForCanvas (mc, 0)) + ", "
           + juce::String (SelfTestAccess::workspacePageForCanvas (mc, 1)));
    check (SelfTestAccess::workspaceCanvas (mc, 0) != SelfTestAccess::workspaceCanvas (mc, 1),
           "WP9 the canvases are different canvases");

    // --- the audio page stays single ---------------------------------------------
    check (SelfTestAccess::currentPage (mc) == pageBefore,
           "WP9 the workspace does not change the playing page",
           juce::String (SelfTestAccess::currentPage (mc)));
    check (SelfTestAccess::pageCount (mc) == 2,
           "WP9 the workspace adds no page");

    // --- the canvases edit their own pages -----------------------------------------
    {
        const int p0 = SelfTestAccess::pageArcCount (mc, 0);
        const int p1 = SelfTestAccess::pageArcCount (mc, 1);
        auto* second = SelfTestAccess::workspaceCanvas (mc, 1);
        bool drew = false;
        if (second != nullptr)
        {
            // the gesture is a transaction, like a real drag
            second->onEditStart ("Draw");
            drew = SelfTestAccess::commitStroke (*second, { { 100.0f, 100.0f },
                                                  { 200.0f, 150.0f } });
            second->onEditEnd();
        }
        check (drew, "WP9 the second canvas draws");
        check (SelfTestAccess::pageArcCount (mc, 1) == p1 + 1,
               "WP9 the stroke lands on the second canvas's page",
               juce::String (SelfTestAccess::pageArcCount (mc, 1) - p1));
        check (SelfTestAccess::pageArcCount (mc, 0) == p0,
               "WP9 the other page is untouched",
               juce::String (SelfTestAccess::pageArcCount (mc, 0) - p0));
    }

    // --- the app's own canvas edits its own page ---------------------------------
    {
        const int p0 = SelfTestAccess::pageArcCount (mc, 0);
        const int p1 = SelfTestAccess::pageArcCount (mc, 1);
        auto* first = SelfTestAccess::workspaceCanvas (mc, 0);
        bool drew = false;
        if (first != nullptr)
        {
            first->onEditStart ("Draw");
            drew = SelfTestAccess::commitStroke (*first, { { 120.0f, 120.0f },
                                                 { 220.0f, 170.0f } });
            first->onEditEnd();
        }
        check (drew, "WP9 the app's canvas draws");
        check (SelfTestAccess::pageArcCount (mc, 0) == p0 + 1,
               "WP9 the stroke lands on the app's page",
               juce::String (SelfTestAccess::pageArcCount (mc, 0) - p0));
        check (SelfTestAccess::pageArcCount (mc, 1) == p1,
               "WP9 the other page is still untouched",
               juce::String (SelfTestAccess::pageArcCount (mc, 1) - p1));
    }

    // --- the stroke is one undo step ------------------------------------------------
    {
        const int before = SelfTestAccess::pageArcCount (mc, 1);
        const int depth = mc.undoDepth();
        auto* second = SelfTestAccess::workspaceCanvas (mc, 1);
        bool drew = false;
        if (second != nullptr)
        {
            second->onEditStart ("Draw");
            drew = SelfTestAccess::commitStroke (*second, { { 140.0f, 130.0f },
                                                  { 240.0f, 180.0f } });
            second->onEditEnd();
        }
        check (drew, "WP9 the second canvas draws again");
        check (mc.undoDepth() == depth + 1,
               "WP9 the stroke is one undo step",
               juce::String (mc.undoDepth() - depth));
        mc.undo();
        check (SelfTestAccess::pageArcCount (mc, 1) == before,
               "WP9 the undo takes the stroke back",
               juce::String (SelfTestAccess::pageArcCount (mc, 1) - before));
        check (SelfTestAccess::workspaceOpen (mc),
               "WP9 the workspace survives the undo");
    }

    // --- the canvases zoom on their own ----------------------------------------------
    {
        const double z0 = SelfTestAccess::workspaceCanvas (mc, 0)->getTimeZoom();
        const double z1 = SelfTestAccess::workspaceCanvas (mc, 1)->getTimeZoom();
        SelfTestAccess::workspaceCanvas (mc, 1)->zoomBy (2.0);
        check (std::abs (SelfTestAccess::workspaceCanvas (mc, 1)->getTimeZoom() - z1 * 2.0) < 1e-6,
               "WP9 a canvas zooms on its own",
               juce::String (SelfTestAccess::workspaceCanvas (mc, 1)->getTimeZoom(), 3));
        check (std::abs (SelfTestAccess::workspaceCanvas (mc, 0)->getTimeZoom() - z0) < 1e-9,
               "WP9 the other canvas keeps its zoom",
               juce::String (SelfTestAccess::workspaceCanvas (mc, 0)->getTimeZoom(), 3));
    }

    // --- the playing page is marked ----------------------------------------------------
    check (SelfTestAccess::workspaceActiveCanvas (mc) == 0,
           "WP9 the playing page is marked",
           juce::String (SelfTestAccess::workspaceActiveCanvas (mc)));
    check (SelfTestAccess::workspaceActivePage (mc) == SelfTestAccess::currentPage (mc),
           "WP9 the marked page is the page the transport plays",
           juce::String (SelfTestAccess::workspaceActivePage (mc)));

    // --- the layout travels with the piece ------------------------------------------------
    {
        SelfTestAccess::setWorkspaceSplit (mc, 0.6);
        const auto var = mc.pieceToVar();
        const auto w = var.getProperty ("workspace", juce::var());
        check (w.isObject(),
               "WP9 the piece carries the workspace");
        auto* arr = w.getProperty ("pages", juce::var()).getArray();
        check (arr != nullptr && arr->size() == 2,
               "WP9 the piece carries the pages",
               arr != nullptr ? juce::String (arr->size()) : juce::String ("none"));
        check (std::abs ((double) w.getProperty ("split", 0.0) - 0.6) < 1e-6,
               "WP9 the piece carries the split",
               juce::String ((double) w.getProperty ("split", 0.0), 3));

        // and it comes back
        auto mc2Holder = std::make_unique<MainComponent> (true);
        auto& mc2 = *mc2Holder;
        mc2.setSize (1280, 800);
        check (mc2.loadFromVar (var), "WP9 the piece with a workspace loads");
        check (SelfTestAccess::workspaceOpen (mc2),
               "WP9 the workspace comes back");
        check (SelfTestAccess::workspaceCanvasCount (mc2) == 2
               && SelfTestAccess::workspacePageForCanvas (mc2, 0) == 0
               && SelfTestAccess::workspacePageForCanvas (mc2, 1) == 1,
               "WP9 the pages come back",
               juce::String (SelfTestAccess::workspacePageForCanvas (mc2, 0)) + ", "
               + juce::String (SelfTestAccess::workspacePageForCanvas (mc2, 1)));
        check (std::abs (SelfTestAccess::workspaceSplit (mc2) - 0.6) < 1e-6,
               "WP9 the split comes back",
               juce::String (SelfTestAccess::workspaceSplit (mc2), 3));
    }

    // --- a piece without a workspace has none ----------------------------------------------
    {
        auto mc3Holder = std::make_unique<MainComponent> (true);
        auto& mc3 = *mc3Holder;
        mc3.setSize (1280, 800);
        check (mc3.loadFromVar (juce::JSON::parse (twoPages)),
               "WP9 the plain piece loads");
        check (! SelfTestAccess::workspaceOpen (mc3),
               "WP9 a plain piece has no workspace");
        const auto v = mc3.pieceToVar();
        check (! v.getProperty ("workspace", juce::var()).isObject(),
               "WP9 a plain piece writes no workspace key");
    }

    // --- one page cannot have a workspace ---------------------------------------------------
    {
        auto mc4Holder = std::make_unique<MainComponent> (true);
        auto& mc4 = *mc4Holder;
        mc4.setSize (1280, 800);
        check (mc4.loadFromVar (juce::JSON::parse (R"({"pages":[{"duration":10.0,"arcs":[]}]})")),
               "WP9 the one-page piece loads");
        check (! mc4.setWorkspaceOpen (true),
               "WP9 a one-page piece cannot have a workspace");
        check (SelfTestAccess::flashMessage (mc4).contains ("two pages"),
               "WP9 the refusal says what is missing",
               SelfTestAccess::flashMessage (mc4));
        check (! SelfTestAccess::workspaceOpen (mc4),
               "WP9 the refused workspace stays closed");
    }
}

