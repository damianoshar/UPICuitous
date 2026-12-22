#include <JuceHeader.h>
#include "SelfTest.h"
#include "SelfTestAccess.h"
#include "../ScoreEditor.h"
#include "../ReferenceImage.h"
#include "../ScoreGridTheme.h"
#include "../ScoreZoneTheme.h"
#include "../ScoreChromeTheme.h"
#include "../ScoreGuideTheme.h"
#include "../ScoreGestureTheme.h"
#include "../UpicTheme.h"

#include <cmath>
#include <cstdint>
#include <vector>

//==============================================================================
// R5.1 (the review's R043): the score canvas's render - the contract.
//
// ScoreEditor paints the page: the frame, the grid, the sieve zones, the
// arcs, the in-progress stroke, the selection marquee, the playhead, the
// workspace's mark and the hint lines. The review asks for that render to be
// a thing of its own (R043, "Separate ScoreRenderer from ScoreEditor"), so
// the drawing can be read, tested and changed without the editor's event
// handling around it.
//
// This suite is the render's contract, and it comes before the move, as
// every phase in this wave does. It pins what the canvas draws today:
//
// - the background outside the plot and the frame inside it;
// - the time grid (on and off);
// - the pitch lines: the A440 line, a C line, and the sample layer's Ref
//   line;
// - the arcs: the layer rule (an osc arc is not drawn in the sample layer),
//   the dot's colour, and the selection's brighter colour;
// - a zone's translucent fill;
// - the playhead, and its absence at zero;
// - the workspace's mark;
// - the hints (on and off change the image);
// - the render is deterministic, and painting does not mutate the model or
//   the view.
//
// The checks read single pixels at positions the editor's own public mapping
// gives them (timeToX / freqToY), so they do not hard-code the mapping - the
// coordinate mapper is R044's subject. The image is painted off-screen into
// a juce::Image, so no window, no device and no message loop are needed.
//
// The colours are the canvas's own (the same literals ScoreEditor.cpp
// paints); the suite pins them so a renderer extraction cannot change the
// picture by a shade.

namespace
{
    juce::Image render (ScoreEditor& ed)
    {
        juce::Image img (juce::Image::RGB, ed.getWidth(), ed.getHeight(), true);
        juce::Graphics g (img);
        ed.paint (g);
        return img;
    }

    juce::Colour at (const juce::Image& img, int x, int y)
    {
        return img.getPixelAt (juce::jlimit (0, img.getWidth() - 1, x),
                               juce::jlimit (0, img.getHeight() - 1, y));
    }

    int countColour (const juce::Image& img, juce::Colour c)
    {
        int n = 0;
        for (int y = 0; y < img.getHeight(); ++y)
            for (int x = 0; x < img.getWidth(); ++x)
                if (img.getPixelAt (x, y) == c)
                    ++n;
        return n;
    }

    // The renderer blends a translucent colour over the pixel and truncates;
    // `overlaidWith` rounds. The two can differ by one step, so a translucent
    // blend is compared within one.
    bool near (juce::Colour a, juce::Colour b, int tol = 1)
    {
        return std::abs (a.getRed()   - b.getRed())   <= tol
            && std::abs (a.getGreen() - b.getGreen()) <= tol
            && std::abs (a.getBlue()  - b.getBlue())  <= tol
            && std::abs (a.getAlpha() - b.getAlpha()) <= tol;
    }

    int countNear (const juce::Image& img, juce::Colour c, int tol = 1)
    {
        int n = 0;
        for (int y = 0; y < img.getHeight(); ++y)
            for (int x = 0; x < img.getWidth(); ++x)
                if (near (img.getPixelAt (x, y), c, tol))
                    ++n;
        return n;
    }

    // The pointer's events, the way the app's own UI tests do it.
    juce::MouseEvent event (ScoreEditor& ed, juce::Point<float> pos,
                             juce::ModifierKeys mods, bool dragged,
                             juce::Point<float> downPos)
    {
        const auto now = juce::Time::getCurrentTime();
        const auto src = juce::Desktop::getInstance().getMainMouseSource();
        return juce::MouseEvent (src, pos, mods, 1.0f,
                                 0.0f, 0.0f, 0.0f, 0.0f, &ed, &ed, now, downPos, now, 1, dragged);
    }

    std::uint64_t imageHash (const juce::Image& img)
    {
        std::uint64_t h = 1469598103934665603ull;
        for (int y = 0; y < img.getHeight(); ++y)
            for (int x = 0; x < img.getWidth(); ++x)
            {
                const auto argb = img.getPixelAt (x, y).getARGB();
                for (int b = 0; b < 4; ++b)
                {
                    h ^= (std::uint8_t) ((argb >> (b * 8)) & 0xffu);
                    h *= 1099511628211ull;
                }
            }
        return h;
    }

    // A page with two waves, an arc and a zone, bound to a standalone editor.
    struct Rig
    {
        std::vector<upic::Waveform> waves;
        upic::Page page;
        double playhead = 0.0;
        juce::CriticalSection lock;
        ScoreEditor ed;

        Rig()
        {
            waves.emplace_back (7, "Red", juce::Colours::red);
            waves.emplace_back (8, "Green", juce::Colours::lime);
            page.durationSec = 8.0;

            ed.setModelLock (&lock);
            ed.bind (&page, &waves, &playhead, nullptr);
            ed.setSize (800, 400);
        }
    };

    // The plot's own margins (the same four numbers ScoreEditor.cpp uses).
    constexpr int kPlotLeft = 6, kPlotTop = 4;
    constexpr int kPlotRight = 794, kPlotBottom = 394;
}

void upic::runScoreRenderChecks (SelfTest& t)
{
    auto check = [&t] (bool ok, const juce::String& name, const juce::String& detail = {})
    {
        t.check (ok, name, detail);
    };

    {
        Rig rig;
        const auto empty = imageHash (render (rig.ed));
        const auto arcCount = rig.page.arcs.size();
        rig.ed.setPitchTracePreview ({ { 0.1, 280.0 }, { 1.6, 480.0 }, { 2.8, 345.0 } });
        check (imageHash (render (rig.ed)) != empty && rig.page.arcs.size() == arcCount,
               "D15 pitch trace preview visibly overlays the score without editing the page");
        rig.ed.setPitchTracePreview ({});
        check (imageHash (render (rig.ed)) == empty, "D15 clearing the ghost restores the original canvas");
    }

    // --- the canvas and its frame -------------------------------------------
    {
        Rig rig;
        rig.ed.setShowGrid (false);
        const auto img = render (rig.ed);

        check (at (img, 2, 2) == upic::uiBackground(),
               "R5.1 the canvas paints the background outside the plot",
               at (img, 2, 2).toDisplayString (true));

        check (at (img, 400, 200) == juce::Colour (0xff1e1e26),
               "R5.1 the plot frame is filled",
               at (img, 400, 200).toDisplayString (true));

        bool border = false;
        for (int x = kPlotLeft - 1; x <= kPlotLeft + 2; ++x)
            border = border || at (img, x, 200) == juce::Colour (0xff34343f);
        check (border,
               "R5.1 the plot has a border",
               at (img, kPlotLeft, 200).toDisplayString (true));
    }

    // --- the grid ------------------------------------------------------------
    {
        Rig rig;
        const int x = (int) rig.ed.timeToX (1.5);

        rig.ed.setShowGrid (true);
        auto img = render (rig.ed);

        const auto gridPixels = countColour (img, juce::Colour (0xff2a2a35));
        check (gridPixels > 100,
               "R5.1 the time grid is drawn",
               juce::String (gridPixels));

        const int yA = (int) rig.ed.freqToY (440.0);
        check (at (img, x, yA) == juce::Colour (0xffff9f0a),
               "R5.1 the A440 line is orange",
               at (img, x, yA).toDisplayString (true));

        const int yC = (int) rig.ed.freqToY (upic::midiToFreq (60.0));
        check (at (img, x, yC) == juce::Colour (0xff3a3a4d),
               "R5.1 a C line is drawn",
               at (img, x, yC).toDisplayString (true));

        // R5.16: the grid's other two roles - the faint pitch lines and the
        // labels - are part of the same look.
        check (countColour (img, juce::Colour (0xff26262f)) > 0,
               "R5.16 the faint pitch lines are drawn",
               juce::String (countColour (img, juce::Colour (0xff26262f))));

        const int yF = (int) rig.ed.freqToY (upic::midiToFreq (65.0));
        check (at (img, x, yF) == juce::Colour (0xff26262f),
               "R5.16 a faint pitch line is faint",
               at (img, x, yF).toDisplayString (true));

        check (countColour (img, juce::Colour (0xff8a8a99)) > 0,
               "R5.16 the grid's labels are drawn",
               juce::String (countColour (img, juce::Colour (0xff8a8a99))));

        // R5.16: the theme holds the grid's five roles.
        check (countColour (img, juce::Colour (upic::score_grid_theme::look().grid)) > 100,
               "R5.16 the theme's grid is the score's time grid",
               juce::String (countColour (img, juce::Colour (upic::score_grid_theme::look().grid))));
        check (countColour (img, juce::Colour (upic::score_grid_theme::look().faintLine)) > 0,
               "R5.16 the theme's faint line is the score's faint line",
               juce::String (countColour (img, juce::Colour (upic::score_grid_theme::look().faintLine))));
        check (at (img, x, yC) == juce::Colour (upic::score_grid_theme::look().strongLine),
               "R5.16 the theme's strong line is the score's C line",
               at (img, x, yC).toDisplayString (true));
        check (at (img, x, yA) == juce::Colour (upic::score_grid_theme::look().referenceLine),
               "R5.16 the theme's reference line is the score's A440 line",
               at (img, x, yA).toDisplayString (true));
        check (countColour (img, juce::Colour (upic::score_grid_theme::look().label)) > 0,
               "R5.16 the theme's label is the score's label",
               juce::String (countColour (img, juce::Colour (upic::score_grid_theme::look().label))));

        rig.ed.setShowGrid (false);
        img = render (rig.ed);
        const auto gridOffPixels = countColour (img, juce::Colour (0xff2a2a35));
        // A strict zero is rasteriser-dependent: Linux can leave one
        // antialiased pixel that lands exactly on the grid colour. The switch
        // must remove the lines, not every coincidental blend.
        check (gridOffPixels * 100 < gridPixels,
               "R5.1 the grid can be switched off",
               juce::String (gridOffPixels) + " of " + juce::String (gridPixels));
    }

    // --- the sample layer's Ref line ----------------------------------------
    {
        Rig rig;
        rig.ed.setLayer (1);
        rig.ed.setCurrentVoice (0, 0, 0.8f, 0, 1, 440.0);

        const auto img = render (rig.ed);
        const int x = (int) rig.ed.timeToX (1.5);
        const int y = (int) rig.ed.freqToY (440.0);
        check (at (img, x, y) == juce::Colour (0xffff9f0a),
               "R5.1 the sample layer's Ref line is orange",
               at (img, x, y).toDisplayString (true));
    }

    // --- the arcs ------------------------------------------------------------
    {
        Rig rig;
        upic::Arc arc;
        arc.id = 1;
        arc.mode = 0;
        arc.waveformId = 7;
        arc.points = { { 2.0, 300.0 } };
        rig.page.arcs.push_back (arc);
        rig.ed.setShowGrid (false);

        auto img = render (rig.ed);
        const int ax = (int) rig.ed.timeToX (2.0);
        const int ay = (int) rig.ed.freqToY (300.0);

        check (at (img, ax, ay) == juce::Colours::red.brighter (0.3f),
               "R5.1 the arc's dot is drawn in its wave's colour",
               at (img, ax, ay).toDisplayString (true));

        rig.ed.setLayer (1);
        img = render (rig.ed);
        check (at (img, ax, ay) == juce::Colour (0xff1e1e26),
               "R5.1 the osc arc is not drawn in the sample layer",
               at (img, ax, ay).toDisplayString (true));

        rig.ed.setLayer (0);
        rig.ed.setSelectedArc (1);
        img = render (rig.ed);
        check (at (img, ax, ay) == juce::Colours::red.brighter (0.6f).brighter (0.3f),
               "R5.1 a selected arc's dot is brighter",
               at (img, ax, ay).toDisplayString (true));
        rig.ed.setSelectedArc (-1);
    }

    // --- a sieve zone --------------------------------------------------------
    {
        Rig rig;
        upic::SieveZone zone;
        zone.id = 1;
        zone.t0 = 3.0;
        zone.t1 = 5.0;
        zone.f0 = 200.0;
        zone.f1 = 800.0;
        zone.m = 12;
        zone.remainders = { 0 };
        zone.timeGrid = 0.0;
        zone.stickiness = 1.0;
        rig.page.zones.push_back (zone);

        rig.ed.setShowGrid (false);
        rig.ed.setLayer (1); // no pitch guides in this layer

        const auto img = render (rig.ed);
        const int zx = (int) rig.ed.timeToX (4.0);
        const int zy = (int) rig.ed.freqToY (400.0);
        const auto expected = juce::Colour (0xff1e1e26)
                                  .overlaidWith (juce::Colour (0x2a5ac8fa));

        check (near (at (img, zx, zy), expected),
               "R5.1 a zone is a translucent fill",
               at (img, zx, zy).toDisplayString (true) + " vs "
                   + expected.toDisplayString (true));
    }

    // --- R5.17: the sieve zone's palette -------------------------------------
    {
        Rig rig;
        upic::SieveZone zone;
        zone.id = 1;
        // the zone's edges are placed on whole pixels, so the border's pixels
        // are the border's colour and not a blend of two rows
        zone.t0 = 2.0;
        zone.t1 = 4.0;
        zone.f0 = rig.ed.yToFreq (316.0f);
        zone.f1 = rig.ed.yToFreq (238.0f);
        zone.m = 12;
        zone.remainders = { 0 };
        zone.timeGrid = 0.0;
        zone.stickiness = 1.0;
        rig.page.zones.push_back (zone);

        rig.ed.setShowGrid (false);
        rig.ed.setLayer (1); // no pitch guides in this layer

        const auto img = render (rig.ed);
        const auto zr = SelfTestAccess::zoneRect (rig.ed, 1);
        const auto canvas = juce::Colour (0xff1e1e26);
        const auto fill = canvas.overlaidWith (juce::Colour (0x2a5ac8fa));
        const auto border = fill.overlaidWith (juce::Colour (0x805ac8fa));

        const int insideX = (int) std::lround (zr.getX()) + 60;
        const int insideY = (int) std::lround (zr.getY()) + 40;
        check (near (at (img, insideX, insideY), fill),
               "R5.17 the zone's fill is translucent",
               at (img, insideX, insideY).toDisplayString (true) + " vs "
                   + fill.toDisplayString (true));

        const int borderX = (int) std::lround (zr.getX()) + 60;
        const int borderY = (int) std::lround (zr.getY());
        check (near (at (img, borderX, borderY), border),
               "R5.17 the zone's border is drawn",
               at (img, borderX, borderY).toDisplayString (true) + " vs "
                   + border.toDisplayString (true));

        const int leftX = (int) std::lround (zr.getX());
        const int leftY = (int) std::lround (zr.getY()) + 40;
        check (near (at (img, leftX, leftY), border),
               "R5.17 the zone's border is drawn on the left too",
               at (img, leftX, leftY).toDisplayString (true) + " vs "
                   + border.toDisplayString (true));

        check (countColour (img, juce::Colour (0xffb8e0ff)) > 0,
               "R5.17 the zone's label is drawn",
               juce::String (countColour (img, juce::Colour (0xffb8e0ff))));

        // R5.17: the theme holds the zones' four roles.
        const auto themedFill = canvas.overlaidWith (juce::Colour (upic::score_zone_theme::look().fill));
        const auto themedBorder = themedFill.overlaidWith (juce::Colour (upic::score_zone_theme::look().border));
        check (near (at (img, insideX, insideY), themedFill),
               "R5.17 the theme's fill is the zone's fill",
               at (img, insideX, insideY).toDisplayString (true) + " vs "
                   + themedFill.toDisplayString (true));
        check (near (at (img, borderX, borderY), themedBorder),
               "R5.17 the theme's border is the zone's border",
               at (img, borderX, borderY).toDisplayString (true) + " vs "
                   + themedBorder.toDisplayString (true));
        check (near (at (img, leftX, leftY), themedBorder),
               "R5.17 the theme's border is the zone's border on the left too",
               at (img, leftX, leftY).toDisplayString (true) + " vs "
                   + themedBorder.toDisplayString (true));
        check (countColour (img, juce::Colour (upic::score_zone_theme::look().label)) > 0,
               "R5.17 the theme's label is the zone's label",
               juce::String (countColour (img, juce::Colour (upic::score_zone_theme::look().label))));
    }

    // --- the playhead --------------------------------------------------------
    {
        Rig rig;
        rig.playhead = 6.0;
        rig.ed.setPlaying (true);

        auto img = render (rig.ed);
        const int x = (int) rig.ed.timeToX (6.0);
        check (at (img, x, 200) == juce::Colour (0xffff375f),
               "R5.1 the playhead is drawn",
               at (img, x, 200).toDisplayString (true));

        rig.ed.setPlaying (false);
        rig.playhead = 0.0;
        img = render (rig.ed);
        check (at (img, x, 200) != juce::Colour (0xffff375f),
               "R5.1 no playhead is drawn at zero",
               at (img, x, 200).toDisplayString (true));

        // R5.18: the playhead's triangle is the same colour as its line. The
        // probe is a column to the left of the line: the triangle's own
        // pixels, not the line's.
        rig.playhead = 6.0;
        rig.ed.setPlaying (true);
        img = render (rig.ed);
        check (at (img, x - 1, kPlotTop + 4) == juce::Colour (0xffff375f),
               "R5.18 the playhead's triangle is drawn",
               at (img, x - 1, kPlotTop + 4).toDisplayString (true));

        // R5.18: the theme holds the playhead's colour.
        check (at (img, x, 200) == juce::Colour (upic::score_chrome_theme::look().playhead),
               "R5.18 the theme's playhead is the score's playhead",
               at (img, x, 200).toDisplayString (true));
        check (at (img, x - 1, kPlotTop + 4) == juce::Colour (upic::score_chrome_theme::look().playhead),
               "R5.18 the theme's playhead is the score's triangle",
               at (img, x - 1, kPlotTop + 4).toDisplayString (true));
    }

    // --- the workspace's mark ------------------------------------------------
    {
        Rig rig;
        rig.ed.setWorkspaceMarked (true, "P1");

        const auto img = render (rig.ed);
        bool left = false;
        for (int x = kPlotLeft - 1; x <= kPlotLeft + 2; ++x)
            left = left || at (img, x, 200) == juce::Colour (0xff30d158);
        check (left,
               "R5.1 the workspace's mark is drawn on the border",
               at (img, kPlotLeft, 200).toDisplayString (true) + " / "
                   + at (img, kPlotLeft + 1, 200).toDisplayString (true));

        // R5.18: the mark's frame is the same colour as its caption.
        check (at (img, kPlotLeft, 200) == juce::Colour (0xff30d158),
               "R5.18 the workspace's mark is drawn",
               at (img, kPlotLeft, 200).toDisplayString (true));

        // R5.18: the theme holds the mark's colour.
        check (at (img, kPlotLeft, 200) == juce::Colour (upic::score_chrome_theme::look().workspaceMark),
               "R5.18 the theme's mark is the score's workspace's mark",
               at (img, kPlotLeft, 200).toDisplayString (true));
    }

    // --- R5.18: the label plate ----------------------------------------------
    {
        Rig rig;
        const auto img = render (rig.ed);
        // the plate is translucent: it is the plate's colour over the canvas
        const auto expected = juce::Colour (0xff1e1e26)
                                  .overlaidWith (juce::Colour (0xcc0e0e14));
        const int n = countNear (img, expected);
        check (n > 0,
               "R5.18 the label plate is painted with its colour",
               juce::String (n) + " / " + expected.toDisplayString (true));

        // R5.18: the theme holds the plate's colour.
        const auto themed = juce::Colour (0xff1e1e26)
                                .overlaidWith (juce::Colour (upic::score_chrome_theme::look().labelPlate));
        const int tn = countNear (img, themed);
        check (tn > 0,
               "R5.18 the theme's plate is the label's plate",
               juce::String (tn) + " / " + themed.toDisplayString (true));
    }

    // --- R5.18: the scrub grip ------------------------------------------------
    {
        Rig rig;
        const auto img = render (rig.ed);
        const auto grip = rig.ed.scrubTargetRect();
        // the grip runs across the plot's centre; the note labels' plates sit
        // at its left end, so the probe reads further along
        const int gx = (int) std::lround (grip.getX()) + 200;
        const int gy = (int) std::lround (grip.getY());
        const auto expected = juce::Colour (0xff1e1e26)
                                  .overlaidWith (juce::Colour (0x5042506a));
        check (near (at (img, gx, gy), expected),
               "R5.18 the scrub grip is drawn",
               at (img, gx, gy).toDisplayString (true) + " vs "
                   + expected.toDisplayString (true));

        // R5.18: the theme holds the grip's colour.
        const auto themed = juce::Colour (0xff1e1e26)
                                .overlaidWith (juce::Colour (upic::score_chrome_theme::look().scrubGrip));
        check (near (at (img, gx, gy), themed),
               "R5.18 the theme's grip is the score's scrub grip",
               at (img, gx, gy).toDisplayString (true) + " vs "
                   + themed.toDisplayString (true));
    }

    // --- R5.19: the sieve's guides -------------------------------------------
    {
        Rig rig;
        rig.ed.setShowGrid (false);
        rig.ed.setSieve (true, 12, { 0 });

        const auto img = render (rig.ed);
        const auto canvas = juce::Colour (0xff1e1e26);
        const auto guide = canvas.overlaidWith (juce::Colour (0x2438bdf8));
        const int yC = (int) rig.ed.freqToY (upic::midiToFreq (60.0));
        check (near (at (img, 400, yC), guide),
               "R5.19 the sieve's pitch guides are drawn",
               at (img, 400, yC).toDisplayString (true) + " vs "
                   + guide.toDisplayString (true));

        // R5.19: the theme holds the page's guide's colour.
        const auto themed = canvas.overlaidWith (juce::Colour (upic::score_guide_theme::look().sieveGuide));
        check (near (at (img, 400, yC), themed),
               "R5.19 the theme's guide is the sieve's guide",
               at (img, 400, yC).toDisplayString (true) + " vs "
                   + themed.toDisplayString (true));
    }

    {
        Rig rig;
        upic::SieveZone zone;
        zone.id = 1;
        zone.t0 = 2.0;
        zone.t1 = 4.0;
        zone.f0 = rig.ed.yToFreq (316.0f);
        zone.f1 = rig.ed.yToFreq (238.0f);
        zone.m = 12;
        zone.remainders = { 0 };
        zone.timeGrid = 2.0;
        zone.stickiness = 1.0;
        rig.page.zones.push_back (zone);

        rig.ed.setShowGrid (false);

        const auto img = render (rig.ed);
        const auto canvas = juce::Colour (0xff1e1e26);
        const auto fill = canvas.overlaidWith (juce::Colour (0x2a5ac8fa));
        // the zone's guides are drawn over the zone's own fill
        const auto zoneGuide = fill.overlaidWith (juce::Colour (0x3048e0a0));
        const int yC = (int) rig.ed.freqToY (upic::midiToFreq (48.0));
        // a column that is not one of the zone's time grid lines (they are
        // every half second), so the probe reads the guide and not the two
        const int x = (int) rig.ed.timeToX (3.25);
        check (near (at (img, x, yC), zoneGuide),
               "R5.19 the zone's pitch guides are drawn",
               at (img, x, yC).toDisplayString (true) + " vs "
                   + zoneGuide.toDisplayString (true));

        const auto zoneGrid = fill.overlaidWith (juce::Colour (0x2848e0a0));
        const int gx = (int) rig.ed.timeToX (3.0);
        check (near (at (img, gx, 300), zoneGrid),
               "R5.19 the zone's time grid is drawn",
               at (img, gx, 300).toDisplayString (true) + " vs "
                   + zoneGrid.toDisplayString (true));

        // R5.19: the theme holds the zone's guides' colours.
        const auto themedZone = fill.overlaidWith (juce::Colour (upic::score_guide_theme::look().zoneSieveGuide));
        check (near (at (img, x, yC), themedZone),
               "R5.19 the theme's guide is the zone's guide",
               at (img, x, yC).toDisplayString (true) + " vs "
                   + themedZone.toDisplayString (true));

        const auto themedGrid = fill.overlaidWith (juce::Colour (upic::score_guide_theme::look().zoneTimeGrid));
        check (near (at (img, gx, 300), themedGrid),
               "R5.19 the theme's grid is the zone's time grid",
               at (img, gx, 300).toDisplayString (true) + " vs "
                   + themedGrid.toDisplayString (true));
    }

    // --- D7: the page's user guides ------------------------------------------
    {
        Rig rig;
        rig.page.guides.push_back ({ true, 2.0 });    // vertical at 2 s
        rig.page.guides.push_back ({ false, 600.0 }); // horizontal at 600 Hz
        rig.ed.setShowGrid (false);
        rig.ed.setSnap (false);

        const auto img = render (rig.ed);
        const auto canvas = juce::Colour (0xff1e1e26);
        const auto guide = canvas.overlaidWith (juce::Colour (upic::score_guide_theme::look().userGuide));
        const int vx = (int) rig.ed.timeToX (2.0);
        check (near (at (img, vx, 200), guide),
               "D7 a vertical user guide is drawn in the guide colour",
               at (img, vx, 200).toDisplayString (true) + " vs " + guide.toDisplayString (true));
        const int hy = (int) rig.ed.freqToY (600.0);
        check (near (at (img, 500, hy), guide),
               "D7 a horizontal user guide is drawn in the guide colour",
               at (img, 500, hy).toDisplayString (true) + " vs " + guide.toDisplayString (true));

        rig.ed.setShowGuides (false);
        const auto hidden = render (rig.ed);
        check (at (hidden, vx, 200) == canvas && at (hidden, 500, hy) == canvas
               && imageHash (hidden) != imageHash (img),
               "D7 hiding the canvas layers hides the user guides",
               at (hidden, vx, 200).toDisplayString (true));
    }

    // --- D7: the geometry snap marker ---------------------------------------
    {
        Rig rig;
        rig.page.guides.push_back ({ true, 5.0 });
        rig.ed.setShowGrid (false);
        rig.ed.setSnapToGeometry (true);
        rig.ed.setTool (ScoreEditor::Measure);

        const juce::Point<float> pA ((float) rig.ed.timeToX (5.02),
                                     (float) rig.ed.freqToY (1000.0));
        const juce::Point<float> pB ((float) rig.ed.timeToX (1.5),
                                     (float) rig.ed.freqToY (400.0));
        rig.ed.mouseDown (event (rig.ed, pA, juce::ModifierKeys(), false, pA));
        rig.ed.mouseDrag (event (rig.ed, pB, juce::ModifierKeys(), true, pA));
        rig.ed.mouseUp (event (rig.ed, pB, juce::ModifierKeys(), false, pA));

        const auto shown = render (rig.ed);
        const auto marker = juce::Colour (upic::score_guide_theme::look().snapMarker);
        check (countNear (shown, marker, 40) > 0,
               "D7 the geometry snap marker is drawn in the marker colour",
               juce::String (countNear (shown, marker, 40)));

        rig.ed.setSnapToGeometry (false);
        const auto hidden = render (rig.ed);
        check (countNear (hidden, marker, 40) == 0
               && imageHash (hidden) != imageHash (shown),
               "D7 the geometry snap marker disappears when geometry snapping is off",
               juce::String (countNear (hidden, marker, 40)));
    }

    // --- R5.20: the gesture ---------------------------------------------------
    {
        Rig rig;
        rig.ed.setShowGrid (false);
        rig.ed.setTool (ScoreEditor::Draw);
        const juce::Point<float> p0 (100.0f, 100.5f);
        const juce::Point<float> p1 (300.0f, 100.5f);
        rig.ed.mouseDown (event (rig.ed, p0, juce::ModifierKeys(), false, p0));
        rig.ed.mouseDrag (event (rig.ed, p1, juce::ModifierKeys(), true, p0));

        const auto img = render (rig.ed);
        const auto expected = juce::Colour (0xff1e1e26)
                                  .overlaidWith (juce::Colours::white.withAlpha (0.9f));
        check (near (at (img, 150, 100), expected),
               "R5.20 the in-progress stroke is drawn",
               at (img, 150, 100).toDisplayString (true) + " vs "
                   + expected.toDisplayString (true));

        // R5.20: the theme holds the ink's colour.
        const auto themed = juce::Colour (0xff1e1e26)
                                .overlaidWith (juce::Colour (upic::score_gesture_theme::look().ink).withAlpha (0.9f));
        check (near (at (img, 150, 100), themed),
               "R5.20 the theme's ink is the stroke's ink",
               at (img, 150, 100).toDisplayString (true) + " vs "
                   + themed.toDisplayString (true));
    }

    {
        Rig rig;
        rig.ed.setShowGrid (false);
        rig.ed.setTool (ScoreEditor::Line);
        const juce::Point<float> p0 (100.0f, 100.5f);
        const juce::Point<float> p1 (300.0f, 100.5f);
        rig.ed.mouseDown (event (rig.ed, p0, juce::ModifierKeys(), false, p0));
        rig.ed.mouseDrag (event (rig.ed, p1, juce::ModifierKeys(), true, p0));

        const auto img = render (rig.ed);
        const auto expected = juce::Colour (0xff1e1e26)
                                  .overlaidWith (juce::Colours::white.withAlpha (0.7f));
        check (near (at (img, 150, 100), expected),
               "R5.20 the rubber band is drawn",
               at (img, 150, 100).toDisplayString (true) + " vs "
                   + expected.toDisplayString (true));

        // R5.20: the theme holds the ink's colour.
        const auto themed = juce::Colour (0xff1e1e26)
                                .overlaidWith (juce::Colour (upic::score_gesture_theme::look().ink).withAlpha (0.7f));
        check (near (at (img, 150, 100), themed),
               "R5.20 the theme's ink is the rubber band's ink",
               at (img, 150, 100).toDisplayString (true) + " vs "
                   + themed.toDisplayString (true));
    }

    // --- D1: the polyline in progress -------------------------------------------
    {
        Rig rig;
        rig.ed.setShowGrid (false);
        rig.ed.setSnap (false);
        rig.ed.setTool (ScoreEditor::Polyline);

        const juce::Point<float> p0 (100.0f, 100.5f);
        const juce::Point<float> p1 (300.5f, 100.5f);
        const juce::Point<float> p2 (300.5f, 250.5f);

        // first click: the vertex is placed; the pointer at p1 draws the rubber band
        rig.ed.mouseDown (event (rig.ed, p0, juce::ModifierKeys(), false, p0));
        rig.ed.mouseUp (event (rig.ed, p0, juce::ModifierKeys(), false, p0));
        rig.ed.mouseMove (event (rig.ed, p1, juce::ModifierKeys(), false, p1));

        auto img = render (rig.ed);
        const auto band = juce::Colour (0xff1e1e26)
                              .overlaidWith (juce::Colour (upic::score_gesture_theme::look().ink).withAlpha (0.7f));
        check (near (at (img, 200, 100), band),
               "D1 the polyline's rubber band is drawn in the gesture ink",
               at (img, 200, 100).toDisplayString (true) + " vs " + band.toDisplayString (true));

        // second click at p1: the first segment is placed; the rubber band moves on
        rig.ed.mouseDown (event (rig.ed, p1, juce::ModifierKeys(), false, p1));
        rig.ed.mouseUp (event (rig.ed, p1, juce::ModifierKeys(), false, p1));
        rig.ed.mouseMove (event (rig.ed, p2, juce::ModifierKeys(), false, p2));

        img = render (rig.ed);
        const auto placed = juce::Colour (0xff1e1e26)
                                .overlaidWith (juce::Colour (upic::score_gesture_theme::look().ink).withAlpha (0.9f));
        check (near (at (img, 200, 100), placed),
               "D1 the polyline's placed segment is drawn in the gesture ink",
               at (img, 200, 100).toDisplayString (true) + " vs " + placed.toDisplayString (true));
        check (near (at (img, 300, 180), band),
               "D1 the polyline's rubber band follows the pointer",
               at (img, 300, 180).toDisplayString (true) + " vs " + band.toDisplayString (true));
    }

    {
        // Shift constrains the rubber band to 90 degrees: a near-vertical
        // pointer snaps to the last vertex's x.
        Rig rig;
        rig.ed.setShowGrid (false);
        rig.ed.setSnap (false);
        rig.ed.setTool (ScoreEditor::Polyline);
        const juce::Point<float> p0 (100.5f, 100.5f);
        const juce::Point<float> pNearVertical (95.0f, 250.0f);

        rig.ed.mouseDown (event (rig.ed, p0, juce::ModifierKeys(), false, p0));
        rig.ed.mouseUp (event (rig.ed, p0, juce::ModifierKeys(), false, p0));
        rig.ed.mouseMove (event (rig.ed, pNearVertical,
                                 juce::ModifierKeys (juce::ModifierKeys::shiftModifier),
                                 false, p0));

        const auto img = render (rig.ed);
        const auto band = juce::Colour (0xff1e1e26)
                              .overlaidWith (juce::Colour (upic::score_gesture_theme::look().ink).withAlpha (0.7f));
        check (near (at (img, 100, 230), band),
               "D1 Shift snaps the polyline's rubber band to 90 degrees",
               at (img, 100, 230).toDisplayString (true) + " vs " + band.toDisplayString (true));
        check (at (img, 97, 230) == juce::Colour (0xff1e1e26),
               "D1 the unconstrained diagonal is not drawn",
               at (img, 97, 230).toDisplayString (true));
    }

    {
        Rig rig;
        rig.ed.setShowGrid (false);
        rig.ed.setTool (ScoreEditor::Zone);
        const juce::Point<float> p0 (100.0f, 100.0f);
        const juce::Point<float> p1 (300.0f, 200.0f);
        rig.ed.mouseDown (event (rig.ed, p0, juce::ModifierKeys(), false, p0));
        rig.ed.mouseDrag (event (rig.ed, p1, juce::ModifierKeys(), true, p0));

        const auto img = render (rig.ed);
        const auto expected = juce::Colour (0xff1e1e26)
                                  .overlaidWith (juce::Colours::white.withAlpha (0.5f));
        check (near (at (img, 150, 100), expected),
               "R5.20 the zone's rubber rectangle is drawn",
               at (img, 150, 100).toDisplayString (true) + " vs "
                   + expected.toDisplayString (true));

        // R5.20: the theme holds the ink's colour.
        const auto themed = juce::Colour (0xff1e1e26)
                                .overlaidWith (juce::Colour (upic::score_gesture_theme::look().ink).withAlpha (0.5f));
        check (near (at (img, 150, 100), themed),
               "R5.20 the theme's ink is the rubber rectangle's ink",
               at (img, 150, 100).toDisplayString (true) + " vs "
                   + themed.toDisplayString (true));
    }

    {
        Rig rig;
        rig.ed.setShowGrid (false);
        rig.ed.setTool (ScoreEditor::Select);
        const juce::Point<float> p0 (100.0f, 100.0f);
        const juce::Point<float> p1 (300.0f, 200.0f);
        rig.ed.mouseDown (event (rig.ed, p0, juce::ModifierKeys(), false, p0));
        rig.ed.mouseDrag (event (rig.ed, p1, juce::ModifierKeys(), true, p0));

        const auto img = render (rig.ed);
        const auto fill = juce::Colour (0xff1e1e26)
                              .overlaidWith (juce::Colour (0x30ffffff));
        check (near (at (img, 200, 150), fill),
               "R5.20 the marquee's fill is drawn",
               at (img, 200, 150).toDisplayString (true) + " vs "
                   + fill.toDisplayString (true));

        check (at (img, 150, 100) == juce::Colour (0xff8ab0ff),
               "R5.20 the marquee's frame is drawn",
               at (img, 150, 100).toDisplayString (true));

        // R5.20: the theme holds the marquee's colours.
        const auto themedFill = juce::Colour (0xff1e1e26)
                                    .overlaidWith (juce::Colour (upic::score_gesture_theme::look().marqueeFill));
        check (near (at (img, 200, 150), themedFill),
               "R5.20 the theme's fill is the marquee's fill",
               at (img, 200, 150).toDisplayString (true) + " vs "
                   + themedFill.toDisplayString (true));

        check (at (img, 150, 100) == juce::Colour (upic::score_gesture_theme::look().marqueeBorder),
               "R5.20 the theme's frame is the marquee's frame",
               at (img, 150, 100).toDisplayString (true));
    }

    // --- the hints, the determinism and the untouched model -----------------
    {
        Rig rig;
        rig.ed.setShowHints (true);
        const auto on = render (rig.ed);
        rig.ed.setShowHints (false);
        const auto off = render (rig.ed);

        check (imageHash (on) != imageHash (off),
               "R5.1 the hints are part of the render");

        // R5.18: the hints' two colours.
        check (countColour (on, juce::Colour (0xff9a9aa5)) > 0,
               "R5.18 the hint's colour is drawn",
               juce::String (countColour (on, juce::Colour (0xff9a9aa5))));
        check (countColour (on, juce::Colour (0xff6f7080)) > 0,
               "R5.18 the sub-hint's colour is drawn",
               juce::String (countColour (on, juce::Colour (0xff6f7080))));

        // R5.18: the theme holds the hints' colours.
        check (countColour (on, juce::Colour (upic::score_chrome_theme::look().hint)) > 0,
               "R5.18 the theme's hint is the score's hint",
               juce::String (countColour (on, juce::Colour (upic::score_chrome_theme::look().hint))));
        check (countColour (on, juce::Colour (upic::score_chrome_theme::look().hintSub)) > 0,
               "R5.18 the theme's sub-hint is the score's sub-hint",
               juce::String (countColour (on, juce::Colour (upic::score_chrome_theme::look().hintSub))));

        rig.ed.setShowHints (true);
        const auto first = render (rig.ed);
        const auto second = render (rig.ed);
        check (imageHash (first) == imageHash (second),
               "R5.1 the render is deterministic");

        const auto arcs = rig.page.arcs.size();
        const auto zones = rig.page.zones.size();
        const auto zoom = rig.ed.getTimeZoom();
        const auto offset = rig.ed.getTimeOffset();
        (void) render (rig.ed);
        check (rig.page.arcs.size() == arcs && rig.page.zones.size() == zones
               && rig.page.durationSec == 8.0
               && rig.ed.getTimeZoom() == zoom && rig.ed.getTimeOffset() == offset,
               "R5.1 painting does not mutate the model or the view");
    }

    // --- the theme holds the grid's look ------------------------------------
    check (upic::score_grid_theme::look().grid == 0xff2a2a35u
           && upic::score_grid_theme::look().faintLine == 0xff26262fu
           && upic::score_grid_theme::look().strongLine == 0xff3a3a4du
           && upic::score_grid_theme::look().referenceLine == 0xffff9f0au
           && upic::score_grid_theme::look().label == 0xff8a8a99u,
           "R5.16 the theme holds the score grid's look");

    const std::uint32_t roles[] = { upic::score_grid_theme::look().grid,
                                    upic::score_grid_theme::look().faintLine,
                                    upic::score_grid_theme::look().strongLine,
                                    upic::score_grid_theme::look().referenceLine,
                                    upic::score_grid_theme::look().label };
    bool distinct = true;
    for (int i = 0; i < 5; ++i)
        for (int j = i + 1; j < 5; ++j)
            distinct = distinct && roles[i] != roles[j];
    check (distinct, "R5.16 the theme keeps the grid's five roles apart");

    // --- the theme holds the zones' look -------------------------------------
    check (upic::score_zone_theme::look().fill == 0x2a5ac8fau
           && upic::score_zone_theme::look().border == 0x805ac8fau
           && upic::score_zone_theme::look().borderSelected == 0xff8ad4ffu
           && upic::score_zone_theme::look().label == 0xffb8e0ffu,
           "R5.17 the theme holds the zones' look");
    const std::uint32_t zoneRoles[] = { upic::score_zone_theme::look().fill,
                                        upic::score_zone_theme::look().border,
                                        upic::score_zone_theme::look().borderSelected,
                                        upic::score_zone_theme::look().label };
    bool zonesApart = true;
    for (int i = 0; i < 4; ++i)
        for (int j = i + 1; j < 4; ++j)
            zonesApart = zonesApart && zoneRoles[i] != zoneRoles[j];
    check (zonesApart, "R5.17 the theme keeps the zones' four roles apart");

    {
        Rig rig;
        rig.ed.setShowGrid (false);
        rig.ed.setShowHints (false);
        upic::Arc arc;
        arc.id = 1;
        arc.waveformId = 7;
        arc.points = { { 1.0, 440.0, 0.1f }, { 7.0, 440.0, 1.0f } };
        rig.page.arcs.push_back (arc);
        const auto centre = (int) std::round (rig.ed.freqToY (440.0));
        const int soft = (int) rig.ed.timeToX (2.0), loud = (int) rig.ed.timeToX (6.0);
        const auto off = render (rig.ed);
        rig.ed.setShowIntensity (true);
        const auto on = render (rig.ed);
        check (at (on, soft, centre).getRed() < at (off, soft, centre).getRed()
                   && at (on, loud, centre).getRed() > at (on, soft, centre).getRed()
                   && rig.page.arcs.front().points.front().i == 0.1f,
               "D11 intensity display fades and thins the quieter part without changing the model");
        rig.ed.setShowIntensity (false);
        check (imageHash (render (rig.ed)) == imageHash (off), "D11 intensity display off restores the default canvas pixels");
    }

    // External references are paint-only. A missing image is pixel-identical
    // to the same scene without an image.
    {
        Rig rig;
        rig.ed.setShowGrid (false);
        rig.ed.setShowHints (false);
        rig.page.id = 41;
        const auto before = imageHash (render (rig.ed));
        juce::TemporaryFile missing (".png");
        auto data = upic::Underlay{};
        data.path = missing.getFile().getFullPathName().toStdString();
        data.fit (rig.page.frame());
        rig.page.underlay = data;
        juce::String notice;
        rig.ed.onNotice = [&] (const juce::String& text) { notice = text; };
        rig.ed.refreshUnderlayImage (true);
        check (imageHash (render (rig.ed)) == before && notice.containsIgnoreCase ("relocate")
                   && ! rig.ed.hasUnderlayImage(),
               "D10 a missing underlay preserves the canvas and offers relocation");
        rig.page.underlay.reset();
        rig.ed.refreshUnderlayImage();

        upic::Page source;
        source.id = 17;
        upic::Arc ghost;
        ghost.id = 8;
        ghost.points = { { 1.0, 440.0 }, { 4.0, 440.0 } };
        source.arcs.push_back (ghost);
        std::vector<upic::Page> pages { source, rig.page };
        upic::score_render::ReferenceLayer view;
        rig.ed.setReferenceSource (&pages, &view);
        check (imageHash (render (rig.ed)) == before, "D10 onion skin off is pixel-identical to the default canvas");
        view.onionEnabled = true;
        view.source = upic::score_render::ReferenceLayer::Source::page;
        view.pageId = source.id;
        std::reverse (pages.begin(), pages.end());
        const auto drawn = imageHash (render (rig.ed));
        const juce::Point<float> onGhost { rig.ed.timeToX (2.0), rig.ed.freqToY (440.0) };
        rig.ed.selectAll();
        check (drawn != before && view.resolve (pages, 41) == &pages[1]
                   && rig.ed.hitTester().pickArc (onGhost) == -1 && rig.ed.getSelectedArcs().empty(),
               "D10 onion ghosts follow the source page ID and cannot be selected or hit-tested");
        rig.ed.setShowGuides (false);
        check (imageHash (render (rig.ed)) == before, "D10 Layers hides the onion skin without changing its preference");
        view.source = upic::score_render::ReferenceLayer::Source::next;
        check (view.resolve (pages, 41) == &pages[1], "D10 the relative next-page option follows page order");
    }

    {
        juce::TemporaryFile png (".png"), jpeg (".jpg"), corrupt (".png");
        juce::Image image (juce::Image::RGB, 12, 8, true, juce::SoftwareImageType());
        {
            juce::Graphics g (image);
            g.fillAll (juce::Colours::red);
        }
        const auto write = [&] (juce::ImageFileFormat& format, const juce::File& file)
        {
            auto out = file.createOutputStream();
            return out != nullptr && format.writeImageToStream (image, *out);
        };
        juce::PNGImageFormat pngFormat;
        juce::JPEGImageFormat jpegFormat;
        const bool pngWritten = write (pngFormat, png.getFile());
        const bool jpegWritten = write (jpegFormat, jpeg.getFile());
        juce::String error;
        check (jpegWritten && upic::reference_image::load (jpeg.getFile().getFullPathName(), error).getWidth() == 12,
               "D10 a bounded JPEG reference decodes");

        uint8_t bmp[58] {};
        bmp[0] = 'B'; bmp[1] = 'M'; bmp[2] = 58; bmp[10] = 54; bmp[14] = 40;
        bmp[18] = 1; bmp[22] = 1; bmp[26] = 1; bmp[28] = 24; bmp[56] = 255;
        const auto bitmap = upic::reference_image::decodeBitmap (bmp, sizeof bmp, error);
        check (bitmap.isValid() && bitmap.getPixelAt (0, 0) == juce::Colours::red,
               "D10 an uncompressed BMP reference decodes");
        bmp[19] = 0x40;
        check (! upic::reference_image::decodeBitmap (bmp, sizeof bmp, error).isValid(),
               "D10 an oversized bitmap is refused before allocating its pixels");

        auto app = std::make_unique<MainComponent> (true);
        app->setSize (1280, 800);
        auto& ed = SelfTestAccess::scoreEditor (*app);
        const auto undo = app->undoDepth();
        const auto pub = app->modelSnapshotPublishCount();
        const auto revision = SelfTestAccess::document (*app).revision();
        auto settings = app->sessionSettingsToVar();
        auto* reference = new juce::DynamicObject();
        reference->setProperty ("enabled", true);
        reference->setProperty ("source", 2);
        reference->setProperty ("pageId", 77);
        reference->setProperty ("opacity", 0.5);
        settings.getDynamicObject()->setProperty ("referenceLayer", juce::var (reference));
        app->sessionSettingsFromVar (settings);
        const auto stored = app->sessionSettingsToVar().getProperty ("referenceLayer", {});
        check ((bool) stored.getProperty ("enabled", false) && (int) stored.getProperty ("pageId", 0) == 77
                   && (int) stored.getProperty ("source", 0) == 2 && (double) stored.getProperty ("opacity", 0.0) == 0.5
                   && app->modelSnapshotPublishCount() == pub && SelfTestAccess::document (*app).revision() == revision,
               "D10 onion settings round-trip without a model change or publication");

        const auto path = png.getFile().getFullPathName();
        const auto before = imageHash (render (ed));
        check (pngWritten && ed.setUnderlayFile (path) && app->pageForTest().underlay
                   && app->pageForTest().underlay->locked && ed.hasUnderlayImage()
                   && app->undoDepth() == undo + 1 && app->modelSnapshotPublishCount() == pub + 1,
               "D10 loading a PNG creates one locked underlay, one undo step and one publication");
        check (imageHash (render (ed)) != before, "D10 a valid underlay is drawn through the score renderer");
        {
            auto& publisher = SelfTestAccess::snapshotPublisher (*app);
            auto* snapshot = publisher.take();
            check (snapshot && snapshot->pages[(size_t) SelfTestAccess::currentPage (*app)].underlay
                       == app->pageForTest().underlay,
                   "D10 the snapshot carries the underlay metadata by value");
            publisher.retireReader();
        }

        const bool wroteCorrupt = corrupt.getFile().replaceWithText ("this is not an image");
        const auto withImage = imageHash (render (ed));
        check (wroteCorrupt && ! ed.setUnderlayFile (corrupt.getFile().getFullPathName())
                   && imageHash (render (ed)) == withImage
                   && app->modelSnapshotPublishCount() == pub + 1
                   && SelfTestAccess::flashMessage (*app).containsIgnoreCase ("corrupt"),
               "D10 a corrupt replacement keeps the current image and emits a notice");
        ed.setUnderlayOpacity (0.25);
        ed.setUnderlayLocked (false);
        const auto beforeBounds = app->modelSnapshotPublishCount();
        ed.armUnderlayBounds();
        const auto from = juce::Point<float> (120.0f, 90.0f);
        const auto to = juce::Point<float> (230.0f, 165.0f);
        ed.mouseDown (event (ed, from, {}, false, from));
        ed.mouseDrag (event (ed, to, {}, true, from));
        check (app->modelSnapshotPublishCount() == beforeBounds,
               "D10 the bounds preview does not publish an intermediate snapshot");
        ed.mouseUp (event (ed, to, {}, true, from));
        const auto& placed = app->pageForTest().underlay;
        check (placed && ! placed->locked && placed->opacity == 0.25
                   && std::abs (placed->t0 - ed.xToTime (from.x)) < 1e-6
                   && std::abs (placed->f0 - ed.yToFreq (to.y)) < 1e-6
                   && app->undoDepth() == undo + 4 && app->modelSnapshotPublishCount() == pub + 4,
               "D10 unlock, opacity and placement are each one undo step and publication");
        ed.removeUnderlay();
        check (! app->pageForTest().underlay && app->undoDepth() == undo + 5
                   && app->modelSnapshotPublishCount() == pub + 5,
               "D10 removing the underlay is one undo step and publication");
        app->undo();
        check (app->pageForTest().underlay && ed.hasUnderlayImage(),
               "D10 undo restores the underlay metadata and its image");
    }

    // --- the theme holds the chrome's look ------------------------------------
    check (upic::score_chrome_theme::look().playhead == 0xffff375fu
           && upic::score_chrome_theme::look().workspaceMark == 0xff30d158u
           && upic::score_chrome_theme::look().scrubGrip == 0x5042506au
           && upic::score_chrome_theme::look().labelPlate == 0xcc0e0e14u
           && upic::score_chrome_theme::look().hint == 0xff9a9aa5u
           && upic::score_chrome_theme::look().hintSub == 0xff6f7080u,
           "R5.18 the theme holds the score chrome's look");

    const std::uint32_t chromeRoles[] = { upic::score_chrome_theme::look().playhead,
                                          upic::score_chrome_theme::look().workspaceMark,
                                          upic::score_chrome_theme::look().scrubGrip,
                                          upic::score_chrome_theme::look().labelPlate,
                                          upic::score_chrome_theme::look().hint,
                                          upic::score_chrome_theme::look().hintSub };
    bool chromeApart = true;
    for (int i = 0; i < 6; ++i)
        for (int j = i + 1; j < 6; ++j)
            chromeApart = chromeApart && chromeRoles[i] != chromeRoles[j];
    check (chromeApart, "R5.18 the theme keeps the chrome's six roles apart");

    // --- the theme holds the guides' look -------------------------------------
    check (upic::score_guide_theme::look().sieveGuide == 0x2438bdf8u
           && upic::score_guide_theme::look().zoneSieveGuide == 0x3048e0a0u
           && upic::score_guide_theme::look().zoneTimeGrid == 0x2848e0a0u
           && upic::score_guide_theme::look().userGuide == 0x78ffc857u
           && upic::score_guide_theme::look().snapMarker == 0xfffff1a8u,
           "R5.19 the theme holds the score guides' look");

    const std::uint32_t guideRoles[] = { upic::score_guide_theme::look().sieveGuide,
                                         upic::score_guide_theme::look().zoneSieveGuide,
                                         upic::score_guide_theme::look().zoneTimeGrid,
                                         upic::score_guide_theme::look().userGuide,
                                         upic::score_guide_theme::look().snapMarker };
    bool guidesApart = true;
    for (int i = 0; i < 5; ++i)
        for (int j = i + 1; j < 5; ++j)
            guidesApart = guidesApart && guideRoles[i] != guideRoles[j];
    check (guidesApart, "R5.19 the theme keeps the guides' five roles apart");

    // --- the theme holds the gesture's look -----------------------------------
    check (upic::score_gesture_theme::look().ink == 0xffffffffu
           && upic::score_gesture_theme::look().marqueeFill == 0x30ffffffu
           && upic::score_gesture_theme::look().marqueeBorder == 0xff8ab0ffu,
           "R5.20 the theme holds the score gesture's look");

    const std::uint32_t gestureRoles[] = { upic::score_gesture_theme::look().ink,
                                           upic::score_gesture_theme::look().marqueeFill,
                                           upic::score_gesture_theme::look().marqueeBorder };
    bool gestureApart = true;
    for (int i = 0; i < 3; ++i)
        for (int j = i + 1; j < 3; ++j)
            gestureApart = gestureApart && gestureRoles[i] != gestureRoles[j];
    check (gestureApart, "R5.20 the theme keeps the gesture's three roles apart");
}
