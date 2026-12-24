#include <JuceHeader.h>
#include "SelfTest.h"
#include "../AmpTableEditor.h"
#include "../ChannelPanel.h"
#include "../EnvelopeEditor.h"
#include "../FreqTableEditor.h"
#include "../PerformanceView.h"
#include "../SequencePanel.h"
#include "../CurvePlot.h"

//==============================================================================
// R5.13 (the review's R053): the curve plot's mapping.
//
// Five curve editors and the envelope inspector all map the same unit square
// onto a plot: x across, and y up from the plot's bottom. They all write the
// arithmetic again:
//
//     x = plot.x + clamp01 (n) * plot.width
//     y = plot.bottom - clamp01 (v) * plot.height
//
// and the inverse for a drag:
//
//     n = clamp01 ((px - plot.x) / max (1, plot.width))
//     v = clamp01 ((plot.bottom - py) / max (1, plot.height))
//
// The amplitude tables and the frequency table also share the freehand rule:
// one sample per three pixels across.
//
// This suite is the mapping's contract. It asks each editor for the plot it
// paints (the same `plotRect()` its curve is mapped onto), checks that the
// plot's frame is really there, and checks that the curve lands where the unit
// square says it should. The drag checks then send the pointer events the app
// sends and compare the committed points with the same arithmetic, written out
// in the suite. The editors keep their own plotting domains (the frequency
// table is logarithmic, the sequence and the performance view use page lanes),
// but the unit square is common.
//
// The pixel probe is a column, not a square: a curve is a function of x, so
// looking along one column catches a vertical error that a square window would
// let slide along a shallow line.
//==============================================================================

namespace
{
    /** A plot's pixel rectangle: the suite's own sketch of the old mapping. */
    struct PlotRef
    {
        float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
    };

    PlotRef plotOf (const juce::Rectangle<float>& r)
    {
        return { r.getX(), r.getY(), r.getWidth(), r.getHeight() };
    }

    // The old editors' arithmetic, written down once in the suite.
    float refX (const PlotRef& p, float n)
    {
        return p.x + juce::jlimit (0.0f, 1.0f, n) * p.w;
    }

    float refY (const PlotRef& p, float v)
    {
        return p.y + p.h - juce::jlimit (0.0f, 1.0f, v) * p.h;
    }

    float refNX (const PlotRef& p, float px)
    {
        return juce::jlimit (0.0f, 1.0f, (px - p.x) / juce::jmax (1.0f, p.w));
    }

    float refNY (const PlotRef& p, float py)
    {
        return juce::jlimit (0.0f, 1.0f, (p.y + p.h - py) / juce::jmax (1.0f, p.h));
    }

    float refNYTop (const PlotRef& p, float py)
    {
        return juce::jlimit (0.0f, 1.0f, (py - p.y) / juce::jmax (1.0f, p.h));
    }

    upic::curve_plot::Plot edgePlot (const PlotRef& p)
    {
        return { p.x, p.y, p.w, p.h };
    }

    float refStep (const PlotRef& p)
    {
        return 3.0f / juce::jmax (1.0f, p.w);
    }

    template <typename Shell>
    juce::Image render (Shell& shell)
    {
        juce::Image img (juce::Image::ARGB, shell.getWidth(), shell.getHeight(), true);
        juce::Graphics g (img);
        shell.paint (g);
        return img;
    }

    juce::Colour at (const juce::Image& img, int x, int y)
    {
        if (x < 0 || y < 0 || x >= img.getWidth() || y >= img.getHeight())
            return {};
        return img.getPixelAt (x, y);
    }

    int channelDistance (juce::Colour a, juce::Colour b)
    {
        return juce::jmax (std::abs (a.getRed()   - b.getRed()),
                           std::abs (a.getGreen() - b.getGreen()),
                           std::abs (a.getBlue()  - b.getBlue()));
    }

    /** Whether the plot's frame is painted at one of its corners. */
    bool framed (const juce::Image& img, const PlotRef& p, juce::Colour c)
    {
        const int l = (int) std::lround (p.x);
        const int t = (int) std::lround (p.y);
        const int r = (int) std::lround (p.x + p.w) - 1;
        const int b = (int) std::lround (p.y + p.h) - 1;
        return channelDistance (at (img, l, t), c) <= 8
            || channelDistance (at (img, r, t), c) <= 8
            || channelDistance (at (img, l, b), c) <= 8
            || channelDistance (at (img, r, b), c) <= 8;
    }

    /** Whether the curve's colour is in the column at x, within `dy` of y. */
    bool curveAt (const juce::Image& img, float x, float y, juce::Colour c,
                  int dy = 1, int tolerance = 32)
    {
        const int cx = (int) std::lround (x), cy = (int) std::lround (y);
        for (int d = -1; d <= 1; ++d)
            for (int e = -dy; e <= dy; ++e)
                if (channelDistance (at (img, cx + d, cy + e), c) <= tolerance)
                    return true;
        return false;
    }

    // The pointer's events, the way the app's own UI tests do it.
    juce::MouseEvent event (juce::Component& c, juce::Point<float> pos,
                            bool dragged, juce::Point<float> downPos)
    {
        const auto now = juce::Time::getCurrentTime();
        const auto src = juce::Desktop::getInstance().getMainMouseSource();
        return juce::MouseEvent (src, pos, juce::ModifierKeys(), 1.0f,
                                 0.0f, 0.0f, 0.0f, 0.0f, &c, &c, now, downPos, now, 1, dragged);
    }

    void drag (juce::Component& c, juce::Point<float> down,
               const std::vector<juce::Point<float>>& path)
    {
        c.mouseDown (event (c, down, false, down));
        for (const auto& p : path)
            c.mouseDrag (event (c, p, true, down));
        c.mouseUp (event (c, path.empty() ? down : path.back(), false, down));
    }

    bool close (float a, float b, float tolerance = 1.0e-5f)
    {
        return std::abs (a - b) <= tolerance;
    }

    bool sameCurve (const std::vector<upic::EnvPoint>& a,
                    const std::vector<upic::EnvPoint>& b)
    {
        if (a.size() != b.size()) return false;
        for (size_t i = 0; i < a.size(); ++i)
            if (! close (a[i].x, b[i].x) || ! close (a[i].y, b[i].y))
                return false;
        return true;
    }
}

void upic::runCurvePlotChecks (upic::SelfTest& t)
{
    auto check = [&t] (bool ok, const juce::String& name, const juce::String& detail = {})
    {
        t.check (ok, name, detail);
    };

    const juce::Colour plotBorder (0xff3a4a6a);   // the overlay canvases' plot frame

    // --- the edge: the mapping written down once --------------------------
    {
        const PlotRef plots[] = {
            { 267.0f, 186.0f, 518.0f, 428.0f },   // an amplitude plot
            { 6.0f, 32.0f, 588.0f, 262.0f },      // the envelope's plot
            { 0.0f, 0.0f, 1.0f, 1.0f },           // the smallest plot
            { 10.0f, 20.0f, 0.0f, 0.0f },         // the degenerate plot
            { 0.5f, 1.5f, 3.25f, 4.75f },         // fractional pixels
        };
        const float ns[] = { -1.0f, 0.0f, 0.25f, 0.5f, 0.999f, 1.0f, 2.0f };

        bool xOk = true, yOk = true, xnOk = true, yNormOk = true, stepOk = true;
        for (const auto& p : plots)
        {
            const auto e = edgePlot (p);
            for (float n : ns)
            {
                xOk = xOk && close (upic::curve_plot::xFor (e, n), refX (p, n));
                yOk = yOk && close (upic::curve_plot::yFor (e, n), refY (p, n));
            }
            const float xs[] = { p.x - 10.0f, p.x, p.x + p.w * 0.25f,
                                 p.x + p.w, p.x + p.w + 10.0f };
            for (float px : xs)
                xnOk = xnOk && close (upic::curve_plot::normX (e, px), refNX (p, px));
            const float ys[] = { p.y - 10.0f, p.y, p.y + p.h * 0.25f,
                                 p.y + p.h, p.y + p.h + 10.0f };
            for (float py : ys)
                yNormOk = yNormOk && close (upic::curve_plot::normY (e, py), refNY (p, py))
                          && close (upic::curve_plot::normYTop (e, py), refNYTop (p, py));
            stepOk = stepOk && close (upic::curve_plot::freehandStep (e), refStep (p));
            const float deltas[] = { 0.0f, refStep (p) * 0.5f, refStep (p), refStep (p) * 3.0f };
            for (float d : deltas)
                stepOk = stepOk
                    && upic::curve_plot::shouldAppend (e, 0.0f, d)
                       == (std::abs (d) >= refStep (p));
        }
        check (xOk, "R5.13 the edge maps x across the plot like the editors did");
        check (yOk, "R5.13 the edge maps y up the plot like the editors did");
        check (xnOk, "R5.13 the edge reads x back like the editors did");
        check (yNormOk, "R5.13 the edge reads y back from the bottom and from the top");
        check (stepOk, "R5.13 the edge keeps the freehand rule: one sample per three pixels");

        const PlotRef p = plots[0];
        const auto e = edgePlot (p);
        const bool deltaOk = close (upic::curve_plot::deltaX (e, p.x + 30.0f, p.x + 10.0f),
                                    20.0f / p.w)
                             && close (upic::curve_plot::deltaY (e, p.y + p.h - 30.0f,
                                                                 p.y + p.h - 10.0f),
                                       20.0f / p.h);
        check (deltaOk, "R5.13 the edge measures a drag in the plot's own units");
    }

    // --- the amplitude tables: the unit square and the freehand rule -------
    {
        AmpTableEditor ed;
        std::vector<upic::Envelope> bank (1);
        bank[0].name = "R5.13";
        bank[0].points = { { 0.0f, 0.0f }, { 0.5f, 0.5f }, { 1.0f, 1.0f } };
        ed.setBank (bank, std::vector<int> (1, 0), 0);
        ed.setBounds (0, 0, 1280, 800);
        const auto img = render (ed);
        const auto plot = plotOf (ed.plotRect());

        check (framed (img, plot, plotBorder),
               "R5.13 the amplitude tables paint their plot's border",
               juce::String (plot.w) + " x " + juce::String (plot.h));

        check (curveAt (img, refX (plot, 0.25f), refY (plot, 0.25f),
                        juce::Colour (0xff5ac8fa))
               && curveAt (img, refX (plot, 0.75f), refY (plot, 0.75f),
                           juce::Colour (0xff5ac8fa)),
               "R5.13 the amplitude tables' curve passes through the plot's unit square");

        std::vector<upic::EnvPoint> committed;
        ed.onCurve = [&committed] (int, const std::vector<upic::EnvPoint>& pts)
        {
            committed = pts;
        };

        const juce::Point<float> down (plot.x + plot.w * 0.1f, plot.y + plot.h * 0.9f);
        std::vector<juce::Point<float>> path;
        for (int i = 1; i <= 40; ++i)
            path.push_back ({ down.x + (float) i, down.y - (float) i });

        drag (ed, down, path);

        // The old rule: the down sample, then a sample whenever the pointer
        // has moved three pixels across since the last one.
        std::vector<upic::EnvPoint> expected;
        auto sample = [&] (juce::Point<float> p)
        {
            const upic::EnvPoint pt { refNX (plot, p.x), refNY (plot, p.y) };
            if (expected.empty()
                || std::abs (pt.x - expected.back().x) >= refStep (plot))
                expected.push_back (pt);
        };
        sample (down);
        for (const auto& p : path) sample (p);
        expected = upic::fullDomainTableCurve (expected);

        check (sameCurve (committed, expected),
               "R5.13 the amplitude tables sample the drag one point per three pixels",
               juce::String ((int) committed.size()) + " vs " + juce::String ((int) expected.size()));

        // a drag past the plot's corner clamps to the unit square
        const juce::Point<float> out (plot.x + plot.w + 50.0f, plot.y + plot.h + 50.0f);
        drag (ed, juce::Point<float> (refX (plot, 0.5f), refY (plot, 0.5f)),
              { out });
        check (! committed.empty()
               && close (committed.back().x, 1.0f)
               && close (committed.back().y, 0.0f),
               "R5.13 the amplitude tables clamp a drag to the plot's unit square",
               committed.empty() ? juce::String ("no commit")
                                 : juce::String (committed.back().x) + ", "
                                   + juce::String (committed.back().y));
    }

    // --- the mixer: the same unit square, and the curve it starts from -----
    {
        ChannelPanel ch;
        std::vector<upic::Channel> bank (1);
        bank[0].name = "R5.13";
        bank[0].envelope = { { 0.0f, 0.0f }, { 0.5f, 0.5f }, { 1.0f, 1.0f } };
        ch.setChannels (bank, 0);
        ch.setBounds (0, 0, 1280, 800);
        const auto img = render (ch);
        const auto plot = plotOf (ch.plotRect());

        check (framed (img, plot, plotBorder),
               "R5.13 the mixer paints its plot's border",
               juce::String (plot.w) + " x " + juce::String (plot.h));

        check (curveAt (img, refX (plot, 0.25f), refY (plot, 0.25f),
                        juce::Colour (0xff5ac8fa))
               && curveAt (img, refX (plot, 0.75f), refY (plot, 0.75f),
                           juce::Colour (0xff5ac8fa)),
               "R5.13 the mixer's curve passes through the plot's unit square");

        std::vector<upic::EnvPoint> committed;
        ch.onCurve = [&committed] (int, const std::vector<upic::EnvPoint>& pts)
        {
            committed = pts;
        };

        const juce::Point<float> down (plot.x + plot.w * 0.1f, plot.y + plot.h * 0.9f);
        std::vector<juce::Point<float>> path;
        for (int i = 1; i <= 12; ++i)
            path.push_back ({ down.x + (float) i * 2.0f, down.y - (float) i * 2.0f });

        drag (ch, down, path);

        // The old rule: the curve it started with, the down sample and every
        // drag sample, sorted across the page.
        std::vector<upic::EnvPoint> expected = bank[0].envelope;
        expected.push_back ({ refNX (plot, down.x), refNY (plot, down.y) });
        for (const auto& p : path)
            expected.push_back ({ refNX (plot, p.x), refNY (plot, p.y) });
        std::sort (expected.begin(), expected.end(),
                   [] (const upic::EnvPoint& a, const upic::EnvPoint& b) { return a.x < b.x; });

        check (sameCurve (committed, expected),
               "R5.13 the mixer adds the drag's points to the curve it started with",
               juce::String ((int) committed.size()) + " vs " + juce::String ((int) expected.size()));
    }

    // --- the envelope inspector: the unit square, the delta and the inverse -
    {
        std::vector<upic::Envelope> envs (1);
        envs[0].colour = juce::Colour (0xff12ab34);
        envs[0].points = { { 0.0f, 0.0f }, { 0.5f, 0.5f }, { 1.0f, 1.0f } };
        int selected = 0;

        EnvelopeEditor ed;
        ed.bind (&envs, &selected);
        ed.setBounds (0, 0, 600, 300);
        const auto img = render (ed);
        // The inspector's plot: the six-pixel inset, less its 26-pixel header
        // (the editor keeps the accessor private; the layout rule is written
        // here so the suite maps onto the same rectangle the editor paints).
        const auto plot = plotOf (ed.getLocalBounds().toFloat().reduced (6).withTrimmedTop (26));

        check (framed (img, plot, juce::Colour (0xff34343f)),
               "R5.13 the envelope inspector paints its plot's border",
               juce::String (plot.w) + " x " + juce::String (plot.h));

        check (curveAt (img, refX (plot, 0.25f), refY (plot, 0.25f), envs[0].colour)
               && curveAt (img, refX (plot, 0.75f), refY (plot, 0.75f), envs[0].colour),
               "R5.13 the envelope's curve passes through the plot's unit square");

        // drag the middle point by a known pixel delta
        int middle = -1;
        for (int i = 0; i < (int) envs[0].points.size(); ++i)
            if (close (envs[0].points[(size_t) i].x, 0.5f)) middle = i;
        ed.selectPoint (middle);

        const juce::Point<float> start (refX (plot, 0.5f), refY (plot, 0.5f));
        const juce::Point<float> end (start.x + plot.w * 0.1f, start.y - plot.h * 0.2f);
        ed.mouseDown (event (ed, start, false, start));
        ed.mouseDrag (event (ed, end, true, start));
        ed.mouseUp (event (ed, end, false, start));

        const auto moved = envs[0].points[(size_t) middle];
        check (close (moved.x, 0.6f) && close (moved.y, 0.7f),
               "R5.13 the envelope drags its point by the pixel delta",
               juce::String (moved.x) + ", " + juce::String (moved.y)
               + "  plot " + juce::String (plot.w) + " x " + juce::String (plot.h));

        // a double-click inserts at the pixel's unit coordinate (the old
        // inspector takes the clicked y, not the curve's y, at that x)
        const juce::Point<float> spot (refX (plot, 0.25f), refY (plot, 0.75f));
        const float clickedY = refNY (plot, spot.y);
        ed.mouseDoubleClick (event (ed, spot, false, spot));

        bool inserted = false;
        for (const auto& p : envs[0].points)
            if (close (p.x, refNX (plot, spot.x)) && close (p.y, clickedY))
                inserted = true;
        check (inserted, "R5.13 the envelope places a double-clicked point at the pixel's unit coordinate",
               juce::String (clickedY));
    }

    // --- the frequency table: the shared x and the freehand rule -----------
    {
        FreqTableEditor fe;
        const double lo = 20.0, hi = 20000.0, mid = std::sqrt (lo * hi);

        // The geometric mean is the middle of the log axis, so this table's
        // log-frequency curve is the identity line (the unit square again).
        upic::FreqSpaceDef def;
        def.editable = true;
        def.points = { { 0.0f, (float) std::log2 (lo) },
                       { 0.5f, (float) std::log2 (mid) },
                       { 1.0f, (float) std::log2 (hi) } };
        fe.open (def, lo, hi, "R5.13");
        fe.setBounds (0, 0, 1280, 800);
        const auto img = render (fe);
        const auto plot = plotOf (fe.plotRect());

        check (framed (img, plot, plotBorder),
               "R5.13 the frequency table paints its plot's border",
               juce::String (plot.w) + " x " + juce::String (plot.h));

        check (curveAt (img, refX (plot, 0.25f), refY (plot, 0.25f),
                        juce::Colour (0xff5ac8fa))
               && curveAt (img, refX (plot, 0.75f), refY (plot, 0.75f),
                           juce::Colour (0xff5ac8fa)),
               "R5.13 the frequency table's curve passes through the plot's unit square");

        std::vector<upic::TablePoint> committed;
        fe.onCommitCurve = [&committed] (const std::vector<upic::TablePoint>& pts)
        {
            committed = pts;
        };

        const juce::Point<float> down (plot.x + plot.w * 0.1f, plot.y + plot.h * 0.9f);
        const juce::Point<float> up (plot.x + plot.w * 0.9f, plot.y + plot.h * 0.1f);
        drag (fe, down, { up });

        const double loLog = std::log2 (lo), hiLog = std::log2 (hi);
        auto freqPoint = [&] (juce::Point<float> p)
        {
            upic::TablePoint tp;
            tp.x = refNX (plot, p.x);
            // the editor's y is the log frequency, measured from the top
            const float ny = refNYTop (plot, p.y);
            tp.log2Hz = (float) (hiLog - (double) ny * (hiLog - loLog));
            return tp;
        };

        const bool ok = committed.size() == 2
                        && close (committed[0].x, freqPoint (down).x)
                        && close (committed[1].x, freqPoint (up).x)
                        && close (committed[0].log2Hz, freqPoint (down).log2Hz, 1.0e-4f)
                        && close (committed[1].log2Hz, freqPoint (up).log2Hz, 1.0e-4f);
        check (ok, "R5.13 the frequency table's line drag maps its pixels back to the curve",
               juce::String ((int) committed.size()) + " points");
    }

    // --- the sequence panel: the shared x across the page ------------------
    {
        SequencePanel sp;
        upic::PerformanceSequence seq;
        seq.name = "R5.13";
        seq.points = { { 0.5, 0, 0.5 }, { 1.5, 0, 1.5 }, { 2.0, 0, 2.0 } };
        sp.setSequences ({ seq }, { 2.0 }, 0, false, false);
        sp.setBounds (0, 0, 1280, 800);
        const auto img = render (sp);
        const auto plot = plotOf (sp.plotRect());

        check (framed (img, plot, plotBorder),
               "R5.13 the sequence panel paints its plot's border",
               juce::String (plot.w) + " x " + juce::String (plot.h));

        const double len = seq.lengthSec();
        check (curveAt (img, refX (plot, (float) (0.5 / len)), refY (plot, 0.25f),
                        juce::Colour (0xff5ac8fa))
               && curveAt (img, refX (plot, (float) (1.5 / len)), refY (plot, 0.75f),
                           juce::Colour (0xff5ac8fa)),
               "R5.13 the sequence's points map across the plot");
    }

    // --- the performance view: the shared x across the trail ---------------
    {
        PerformanceView pv;
        pv.setPages ({ "R5.13" }, { 2.0 }, 0);
        pv.addTrajectoryPoint (0, 0.5, 0.0);
        pv.addTrajectoryPoint (0, 1.0, 1.0);
        pv.addTrajectoryPoint (0, 1.5, 2.0);
        pv.setBounds (0, 0, 1280, 800);
        const auto img = render (pv);
        // The view's plot: the card's padded width past the group list, less
        // the title and the footer and the eight-by-four inset (the editor
        // keeps the accessor private; this is the same rule it paints by).
        auto card = pv.cardRect().reduced (upic::overlay_card::kPaddingX,
                                           upic::overlay_card::kPaddingY);
        card.removeFromTop (26);
        card.removeFromBottom (18);
        auto right = card;
        right.removeFromLeft (juce::jmin (430, card.getWidth()));
        const auto plot = plotOf (right.reduced (8, 4).toFloat());

        check (framed (img, plot, plotBorder),
               "R5.13 the performance view paints its plot's border",
               juce::String (plot.w) + " x " + juce::String (plot.h));

        check (curveAt (img, refX (plot, 0.5f), refY (plot, 0.5f),
                        juce::Colour (0xff5ac8fa)),
               "R5.13 the performance trail maps across the plot");
    }
}
