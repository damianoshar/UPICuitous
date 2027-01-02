#include "HostTestAccess.h"
#include "../ExactValue.h"
#include <JuceHeader.h>
#include "SelfTest.h"
#include "SelfTestAccess.h"
#include "../ScoreEditor.h"
#include "../PageCodec.h"
#include "../FreqSpace.h"   // U9b: the grain the canvas paints is this rule
#include "../ReferenceImage.h"
#include "../ScoreGridTheme.h"
#include "../ScoreZoneTheme.h"
#include "../ScoreChromeTheme.h"
#include "../ScoreGuideTheme.h"
#include "../ScoreGestureTheme.h"
#include "../UpicTheme.h"
#include "../ArcListPanel.h"   // U12: the page listing
#include "../MainComponent.h"  // U12: the sheet the listing and the drawing print on
#include "../PageWorkspace.h"  // U8: the band lives above the workspace's canvases
#include "../Tableau.h"        // U8: the piece end to end, with its joins marked

#include <cmath>
#include <cstdint>
#include <array>
#include <string>
#include <vector>

#if JUCE_WINDOWS
 // U12: the same peak-working-set call SelfTestFiles.cpp makes for WP10.
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <psapi.h>
 #ifdef near   // the 16-bit storage-class macros, and this file has a function
  #undef near // named `near`
 #endif
 #ifdef far
  #undef far
 #endif
#endif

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
#if JUCE_WINDOWS
    // U12: the printed sheet is the one place the app paints a whole A4 bitmap.
    // WP10's ceiling is this process's high-water working set, so the print path
    // records what it costs rather than leaving the edge of that ceiling
    // unexplained. Same lookup as SelfTestFiles.cpp: kernel32 exports it as
    // K32GetProcessMemoryInfo, psapi.dll is the fallback.
    juce::int64 peakWorkingSet()
    {
        using Fn = BOOL (WINAPI*) (HANDLE, PROCESS_MEMORY_COUNTERS*, DWORD);
        static Fn fn = nullptr;
        static bool looked = false;
        if (! looked)
        {
            looked = true;
            if (auto* k32 = GetModuleHandleA ("kernel32.dll"))
                fn = (Fn) (void*) GetProcAddress (k32, "K32GetProcessMemoryInfo");
            if (fn == nullptr)
                if (auto* psapi = LoadLibraryA ("psapi.dll"))
                    fn = (Fn) (void*) GetProcAddress (psapi, "GetProcessMemoryInfo");
        }
        if (fn == nullptr) return 0;
        PROCESS_MEMORY_COUNTERS pmc {};
        if (! fn (GetCurrentProcess(), &pmc, (DWORD) sizeof (pmc))) return 0;
        return (juce::int64) pmc.PeakWorkingSetSize;
    }
#endif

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
    {
        Page page;
        Arc a;
        a.id = 7;
        a.mode = 1;
        a.sampleId = 2;
        a.points = { {0, 440}, {1, 330} };
        page.arcs.push_back (a);
        const auto legacy = pageToVar (page);
        const auto colourOf = [] (const Page& p) { return score_render::arcColour (p, p.arcs.front(), nullptr); };
        t.check (! legacy.hasProperty ("arcColourMode") && ! arcToVar (a).hasProperty ("colour")
                 && colourOf (page) == juce::Colours::cyan, "F7 default colour leaves legacy pieces unchanged");
        page.arcColourMode = 2;
        a.id = 8;
        t.check (colourOf (page) == score_render::arcColour (page, a, nullptr),
                 "F7 two arcs sharing a slot share a colour");
        page.arcColourMode = 3;
        const auto initial = colourOf (page);
        t.check (initial != score_render::arcColour (page, a, nullptr), "F7 neighbouring IDs use different colours");
        ++page.paletteShift;
        auto round = pageFromVar (juce::JSON::parse (juce::JSON::toString (pageToVar (page))));
        t.check (! round.arcs.empty() && initial != colourOf (page) && colourOf (round) == colourOf (page),
                 "F7 regenerated colours persist");
        page.arcs.front().mode = 2;
        const auto neutral = colourOf (page);
        ++page.paletteShift;
        t.check (neutral == colourOf (page), "F7 live arcs keep their neutral colour");
        page.arcs.front().colour = juce::Colours::orange.getARGB();
        round = pageFromVar (juce::JSON::parse (juce::JSON::toString (pageToVar (page))));
        t.check (! round.arcs.empty() && colourOf (round) == juce::Colours::orange,
                 "F7 a live arc keeps an explicit colour across reload");
        page.arcs.front().colour.reset();
        t.check (colourOf (page) == neutral && ! arcToVar (page.arcs.front()).hasProperty ("colour"),
                 "F7 clearing an override restores the automatic colour");
    }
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

    // --- U9b: the page's grain painted as a staircase ------------------------
    //
    // The page's pitch grain steps the drawn curve at play time, so the canvas
    // owes the same read-out: a ladder whose treads are flat and whose risers
    // land where the drawn curve crosses a grain boundary. The arcs here are one
    // octave across six seconds with five divisions to the octave (a step is a
    // fifth of an octave, about four pixels on this plot), so a probe column
    // three pixels off the drawn line can only be the ladder.
    {
        // The arc's own ink: red at 0.95 over the plot's fill, which no grid
        // line, guide or hint colour comes near. The grid is off, so the only
        // red in the picture is the drawing.
        const auto isArcInk = [] (juce::Colour p)
        {
            return p.getRed() > 120 && p.getGreen() < 90 && p.getBlue() < 90;
        };
        const auto inkSpan = [&] (const juce::Image& img, int x)
        {
            int lo = -1, hi = -1;
            for (int y = kPlotTop; y <= kPlotBottom; ++y)
                if (isArcInk (at (img, x, y))) { if (lo < 0) lo = y; hi = y; }
            return std::pair<int, int> (lo, hi);
        };

        Rig rig;
        upic::Arc arc;
        arc.id = 1;
        arc.mode = 0;
        arc.waveformId = 7;
        arc.points = { { 1.0, 400.0 }, { 7.0, 800.0 } };
        rig.page.arcs.push_back (arc);
        rig.ed.setShowGrid (false);
        rig.ed.setShowHints (false);

        const auto plain = render (rig.ed);
        const auto probeT = 5.0;
        const auto xProbe = (int) std::round (rig.ed.timeToX (probeT));
        // The curve as drawn, and the same pitch read through five divisions per
        // octave. The canvas owes the second number; the ear already gets it from
        // UpicEngine::arcPitch, which steps arc.freqAt the same way.
        const double rawUp = 400.0 * std::pow (2.0, (probeT - 1.0) / 6.0);
        const int yRaw = (int) std::round (rig.ed.freqToY (rawUp));
        const int yGrain = (int) std::round (rig.ed.freqToY (
            upic::applyTemperament (rawUp, 5, upic::kDefaultRefFreq)));

        const auto drawn = inkSpan (plain, xProbe);
        check (drawn.first >= 0 && std::abs ((drawn.first + drawn.second) / 2 - yRaw) <= 1,
               "U9b a page without grain paints the curve as drawn",
               juce::String (drawn.first) + ".." + juce::String (drawn.second)
                   + " against " + juce::String (yRaw));

        rig.page.pitchGrain = 5;
        const auto ladder = render (rig.ed);
        const auto stepped = inkSpan (ladder, xProbe);
        // The stroke is two rows wide and a riser column carries both levels, so
        // the reading is taken from the edge the tread sits on: the line as drawn
        // put its ink four rows higher, on the raw pitch.
        check (stepped.second >= 0 && std::abs (stepped.second - yGrain) <= 1
                   && stepped.first - drawn.second >= 2,
               "U9b the canvas steps the curve to the page's grain",
               juce::String (stepped.first) + ".." + juce::String (stepped.second)
                   + " against " + juce::String (yGrain));

        // The tread is flat: a whole run of columns inside one grain sits on the
        // same row, which a diagonal line cannot do (it climbs a pixel every two).
        int flat = 0, bestFlat = 0;
        int last = -8;
        for (int x = xProbe - 30; x <= xProbe + 30; ++x)
        {
            const auto s = inkSpan (ladder, x);
            const int mid = s.first < 0 ? -8 : (s.first + s.second) / 2;
            flat = (mid == last) ? flat + 1 : 1;
            last = mid;
            bestFlat = juce::jmax (bestFlat, flat);
        }
        check (bestFlat >= 12, "U9b the grain's treads are flat on the canvas",
               juce::String (bestFlat) + " columns");

        // The riser: at the boundary the column carries both levels at once.
        int tallest = 0;
        for (int x = xProbe - 60; x <= xProbe + 60; ++x)
        {
            const auto s = inkSpan (ladder, x);
            if (s.first >= 0) tallest = juce::jmax (tallest, s.second - s.first);
        }
        check (tallest >= 4, "U9b the grain's jumps are drawn as risers",
               juce::String (tallest) + " pixels tall");

        // Downward: the same ladder the other way, and the preview only paints.
        upic::Arc down;
        down.id = 2;
        down.mode = 0;
        down.waveformId = 7;
        down.points = { { 1.0, 800.0 }, { 7.0, 400.0 } };
        rig.page.arcs.clear();
        rig.page.arcs.push_back (down);
        const auto falling = render (rig.ed);
        const auto fallT = 2.2;
        const auto fallX = (int) std::round (rig.ed.timeToX (fallT));
        const double rawDown = 800.0 * std::pow (2.0, -(fallT - 1.0) / 6.0);
        const int fallY = (int) std::round (rig.ed.freqToY (
            upic::applyTemperament (rawDown, 5, upic::kDefaultRefFreq)));
        const auto fall = inkSpan (falling, fallX);
        check (fall.first >= 0 && std::abs ((fall.first + fall.second) / 2 - fallY) <= 1,
               "U9b a falling curve steps down through the same grain",
               juce::String (fall.first) + ".." + juce::String (fall.second)
                   + " against " + juce::String (fallY));
        check (upic::exactlyEqual (rig.page.arcs.front().points.front().freq, 800.0)
                   && upic::exactlyEqual (rig.page.arcs.front().points.back().freq, 400.0),
               "U9b the grain leaves the drawn points where they are");

        // Grain off again restores the canvas to the character, which is the
        // compatibility promise the page makes to every older piece.
        rig.page.arcs.clear();
        rig.page.arcs.push_back (arc);
        rig.page.pitchGrain = 0;
        check (imageHash (render (rig.ed)) == imageHash (plain),
               "U9b clearing the page's grain restores the canvas it painted before");
    }

    // --- U9b: the cut highlight marks the line the pointer can reach -------------
    //
    // The Cut tool strokes the arc it holds in the gesture's ink, over the wave's
    // own colour, so a grained page draws that arc twice: once where the grain puts
    // it and once where the composer drew it. The hit tester answers from the
    // ladder, so a highlight left on the stored curve marks a line the pointer
    // cannot find. The ring a join press puts on an endpoint comes from the tool's
    // own screen position for that endpoint, which is the same question one layer
    // down. The arc here is horizontal at a pitch a grain of one moves half an
    // octave, which separates the two candidate rows by more than either stroke is
    // wide; the grid and the hints are off, so the only near-white pixels in the
    // plot are the highlight, its vertical split line (at time zero, outside the
    // probe column) and the arc tag (at the arc's end, outside it too).
    {
        const auto isInk = [] (juce::Colour p)
        {
            return p.getRed() > 180 && p.getGreen() > 180 && p.getBlue() > 180;
        };
        const auto inkBand = [&] (const juce::Image& img, int x)
        {
            int lo = -1, hi = -1;
            for (int y = kPlotTop; y <= kPlotBottom; ++y)
                if (isInk (at (img, x, y))) { if (lo < 0) lo = y; hi = y; }
            return std::pair<int, int> (lo, hi);
        };
        const auto centre = [] (const std::pair<int, int>& band)
        { return (band.first + band.second) / 2; };
        const auto bandText = [] (const std::pair<int, int>& band)
        { return juce::String (band.first) + ".." + juce::String (band.second); };

        Rig rig;
        upic::Arc arc;
        arc.id = 1;
        arc.mode = 0;
        arc.waveformId = 7;
        arc.points = { { 1.0, 370.0 }, { 7.0, 370.0 } };
        rig.page.arcs.push_back (arc);
        rig.page.pitchGrain = 1;
        rig.ed.setShowGrid (false);
        rig.ed.setShowHints (false);

        const int probe = (int) std::round (rig.ed.timeToX (4.0));
        const int yDrawn = (int) std::round (rig.ed.freqToY (370.0));
        const int yPainted = (int) std::round (rig.ed.freqToY (
            upic::applyTemperament (370.0, 1, upic::kDefaultRefFreq)));
        const int shift = std::abs (yPainted - yDrawn);
        t.note ("render: a grain of 1 moves this arc's line " + juce::String (shift) + " px, "
                + juce::String (yDrawn) + " drawn and " + juce::String (yPainted) + " painted");

        check (shift > 8, "U9b the grain moves this arc further than either stroke is wide",
               juce::String (shift) + " px between a 2 px line and a 3 px highlight");

        // The control: in the tool but holding nothing, the column is clean, so the
        // band the next row measures is the held arc's mark and not a standing
        // feature of the canvas.
        rig.ed.setTool (ScoreEditor::Cut);
        const auto idle = inkBand (render (rig.ed), probe);
        check (idle.first < 0, "U9b the cut tool marks only the arc it holds",
               "no ink band expected, found " + bandText (idle));

        SelfTestAccess::setCutArc (rig.ed, 1);
        const auto held = inkBand (render (rig.ed), probe);
        check (held.first >= 0 && std::abs (centre (held) - yPainted) <= 2,
               "U9b the cut highlight is drawn on the ladder the grain paints",
               bandText (held) + " against " + juce::String (yPainted)
                   + ", the curve as drawn at " + juce::String (yDrawn));

        // Clearing the grain sends the mark back to the curve, which is where the
        // arc is then: the row above measures the page's grain, not a fixed place.
        rig.page.pitchGrain = 0;
        const auto plain = inkBand (render (rig.ed), probe);
        check (plain.first >= 0 && std::abs (centre (plain) - yDrawn) <= 2,
               "U9b a page without grain highlights the curve as drawn",
               bandText (plain) + " against " + juce::String (yDrawn));

        // The join ring comes by another road: the tool's own screen position for
        // an endpoint, taken from the stored point, which is what the press had to
        // step over to find the endpoint at all. Pressing at the painted dot is the
        // way the app does it, so the row goes through the pointer rather than
        // through the tool's private state. A join press also holds the split line
        // back, so the only ink in that column is the ring and the highlight the
        // same press puts on the arc - concentric when both follow the grain, and
        // two bands twenty-one pixels apart when the ring does not. The ring is a
        // twelve-pixel circle two units wide, so its own edges, not their midpoint,
        // are what say where its centre is.
        rig.page.pitchGrain = 1;
        rig.ed.setTool (ScoreEditor::Cut);
        const auto dot = juce::Point<float> ((float) rig.ed.timeToX (1.0), (float) yPainted);
        rig.ed.mouseDown (event (rig.ed, dot, juce::ModifierKeys(), false, dot));
        const int ringX = (int) std::round (rig.ed.timeToX (1.0));
        const auto ring = inkBand (render (rig.ed), ringX);
        check (ring.first >= yPainted - 9 && ring.first <= yPainted - 4
                   && ring.second >= yPainted + 4 && ring.second <= yPainted + 9
                   && std::abs (centre (ring) - yPainted) <= 2,
               "U9b a join press rings the endpoint where the grain paints it",
               bandText (ring) + " against a ring centred on " + juce::String (yPainted)
                   + ", the curve as drawn at " + juce::String (yDrawn));
    }

    // --- U9c: the onion ghost wears the grain of the page it came from --------
    //
    // A ghost is another page painted faintly behind this one so a line can be
    // continued by ear and by eye. That page has its own grain, so the ladder the
    // ghost owes the composer is that page's, and the grain under the cursor must
    // leave it alone: two pages at different divisions are the case the feature is
    // for. The ghost is faint and its colour is a theme value, so the ink is found
    // by difference rather than by key - once against a canvas with no ghost at all,
    // and once against the same page read without grain, which is what says the
    // movement came from the grain and not from the overlay's other parts.
    {
        const auto diffBand = [] (const juce::Image& a, const juce::Image& b, int x)
        {
            int lo = -1, hi = -1;
            for (int y = kPlotTop; y <= kPlotBottom; ++y)
                if (a.getPixelAt (x, y) != b.getPixelAt (x, y)) { if (lo < 0) lo = y; hi = y; }
            return std::pair<int, int> (lo, hi);
        };
        const auto centreOf = [] (const std::pair<int, int>& band)
        { return (band.first + band.second) / 2; };
        const auto bandOf = [] (const std::pair<int, int>& band)
        { return juce::String (band.first) + ".." + juce::String (band.second); };

        Rig rig;
        rig.page.id = 41;
        rig.ed.setShowGrid (false);
        rig.ed.setShowHints (false);

        upic::Page source;
        source.id = 17;
        source.durationSec = 8.0;
        upic::Arc ghost;
        ghost.id = 8;
        ghost.mode = 0;
        ghost.waveformId = 7;
        ghost.points = { { 1.0, 370.0 }, { 7.0, 370.0 } };
        source.arcs.push_back (ghost);
        std::vector<upic::Page> pages { source, rig.page };
        upic::score_render::ReferenceLayer view;
        rig.ed.setReferenceSource (&pages, &view);
        view.source = upic::score_render::ReferenceLayer::Source::page;
        view.pageId = source.id;

        const int probe = (int) std::round (rig.ed.timeToX (4.0));
        const int yDrawn = (int) std::round (rig.ed.freqToY (370.0));
        const int yPainted = (int) std::round (rig.ed.freqToY (
            upic::applyTemperament (370.0, 1, upic::kDefaultRefFreq)));
        t.note ("render: a grain of 1 moves this ghost's line " + juce::String (std::abs (yPainted - yDrawn))
                + " px, " + juce::String (yDrawn) + " drawn and " + juce::String (yPainted) + " stepped");

        // Nothing is overlaid, so whatever band appears later is the ghost's own ink.
        const auto bare = render (rig.ed);
        view.onionEnabled = true;
        const auto flat = diffBand (bare, render (rig.ed), probe);
        check (flat.first >= 0 && std::abs (centreOf (flat) - yDrawn) <= 2,
               "U9c a page without grain ghosts the curve as drawn",
               bandOf (flat) + " against " + juce::String (yDrawn));

        pages[0].pitchGrain = 1;
        const auto stepped = diffBand (bare, render (rig.ed), probe);
        check (stepped.first >= 0 && std::abs (centreOf (stepped) - yPainted) <= 2,
               "U9c the onion ghost is painted on the ladder its own page reads",
               bandOf (stepped) + " against " + juce::String (yPainted)
                   + ", drawn at " + juce::String (yDrawn));

        // The same column read at two grains, so the movement is the grain's and not
        // an antialiased edge of the same line: it is larger than either stroke.
        check (std::abs (centreOf (stepped) - centreOf (flat)) > 8,
               "U9c the source page's grain moves its own ghost",
               juce::String (std::abs (centreOf (stepped) - centreOf (flat))) + " px between "
                   + bandOf (flat) + " and " + bandOf (stepped));

        // And the grain that does not belong to that page leaves it where it is:
        // this page steps half an octave, the ghost's page does not step at all.
        pages[0].pitchGrain = 0;
        rig.page.pitchGrain = 1;
        const auto other = diffBand (bare, render (rig.ed), probe);
        check (other.first >= 0 && std::abs (centreOf (other) - centreOf (flat)) <= 1,
               "U9c this page's grain does not move another page's ghost",
               bandOf (other) + " against the ungrained ghost at " + bandOf (flat));
    }

    // --- U9d: the selection box closes on the ladder -------------------------
    //
    // The box is the last thing the grain left behind. It says which arcs are held,
    // it is where eight scale handles live, and it was folded from the stored points
    // while the arc inside it was stroked on the ladder, so on a coarse grain the
    // painted line ran out of the box that names it and the handles sat off the ink.
    // The box's ink is the marquee's own colour and nothing else on this canvas
    // wears it while a click is the only gesture made, so its rectangle is the
    // bounding box of that colour inside the plot - the handles are drawn inside it
    // and cannot widen it. The fixture selects at grain 1 and then clears the grain,
    // which keeps the selection, the arcs and the mapper still and moves only the
    // ladder: the pair of readings is the box's own before and after.
    {
        const auto border = juce::Colour (upic::score_gesture_theme::look().marqueeBorder);
        const auto boxOf = [border] (const juce::Image& img)
        {
            int x0 = -1, x1 = -1, y0 = -1, y1 = -1;
            for (int y = kPlotTop; y <= kPlotBottom; ++y)
                for (int x = kPlotLeft; x <= kPlotRight; ++x)
                    if (at (img, x, y) == border)
                    {
                        if (x0 < 0 || x < x0) x0 = x;
                        if (x > x1) x1 = x;
                        if (y0 < 0 || y < y0) y0 = y;
                        if (y > y1) y1 = y;
                    }
            return std::array<int, 4> { x0, x1, y0, y1 };
        };
        const auto centreY = [] (const std::array<int, 4>& b) { return (b[2] + b[3]) / 2; };
        const auto boxText = [] (const std::array<int, 4>& b)
        {
            return juce::String (b[0]) + ".." + juce::String (b[1]) + " by "
                 + juce::String (b[2]) + ".." + juce::String (b[3]);
        };

        Rig rig;
        upic::Arc arc;
        arc.id = 1;
        arc.mode = 0;
        arc.waveformId = 7;
        arc.points = { { 1.0, 370.0 }, { 7.0, 370.0 } };
        rig.page.arcs.push_back (arc);
        rig.page.pitchGrain = 1;
        rig.ed.setShowGrid (false);
        rig.ed.setShowHints (false);
        rig.ed.setTool (ScoreEditor::Select);

        const int yDrawn = (int) std::round (rig.ed.freqToY (370.0));
        const int yPainted = (int) std::round (rig.ed.freqToY (
            upic::applyTemperament (370.0, 1, upic::kDefaultRefFreq)));

        // A click on the row the grain paints, which is the row the pointer has
        // answered from since the hit tester moved. Nothing is drawn for a box until
        // something is held, and that is the control the first row reads.
        const juce::Point<float> grab (rig.ed.timeToX (4.0f), (float) yPainted);
        const auto held = boxOf (render (rig.ed));
        check (held[0] < 0, "U9d the select tool draws no box before an arc is held",
               "expected no border ink, found " + boxText (held));

        rig.ed.mouseDown (event (rig.ed, grab, juce::ModifierKeys(), false, grab));
        rig.ed.mouseUp (event (rig.ed, grab, juce::ModifierKeys(), false, grab));

        const auto stepped = boxOf (render (rig.ed));
        check (stepped[0] >= 0 && std::abs (centreY (stepped) - yPainted) <= 2,
               "U9d the selection box closes on the ladder the grain paints",
               boxText (stepped) + " against " + juce::String (yPainted)
                   + ", the curve as drawn at " + juce::String (yDrawn));

        rig.page.pitchGrain = 0;
        const auto plain = boxOf (render (rig.ed));
        check (plain[0] >= 0 && std::abs (centreY (plain) - yDrawn) <= 2,
               "U9d a page without grain boxes the curve as drawn",
               boxText (plain) + " against " + juce::String (yDrawn));

        // The box moved with the ladder, and it moved in pitch only: the grain is a
        // pitch rule, so a box that changed its time extent here would be stepping
        // something it has no business touching.
        check (std::abs (centreY (stepped) - centreY (plain)) > 8,
               "U9d the grain moves the box it holds",
               juce::String (std::abs (centreY (stepped) - centreY (plain))) + " px between "
                   + boxText (plain) + " and " + boxText (stepped));

        check (stepped[0] == plain[0] && stepped[1] == plain[1],
               "U9d the pitch grain leaves the box's time alone",
               boxText (plain) + " against " + boxText (stepped));
    }

    // --- U9e: a one-point ghost is stamped on its stepped row -----------------
    //
    // U9c fixed the ghost by handing paintedArc the source page's grain, and said the
    // single-point case went the same way because it reaches the same step. That was a
    // reading of the code, not a measurement: an arc of one point has no staircase, so it
    // lands in paintedArc's fallback loop, and the onion layer then takes a branch of its
    // own that stamps a dot instead of stroking a path. Both halves are measured here.
    // The ink is found by difference against a canvas with no overlay, over the whole plot
    // rather than one column, because the row that says the dot branch ran is the ink's
    // *width*: a stamp is a few pixels wide about the point's own time, and a stroke would
    // run the length of the arc. The grain moves it and the control page does not.
    {
        const auto inkOf = [] (const juce::Image& a, const juce::Image& b)
        {
            int x0 = -1, x1 = -1, y0 = -1, y1 = -1;
            for (int y = kPlotTop; y <= kPlotBottom; ++y)
                for (int x = kPlotLeft; x <= kPlotRight; ++x)
                    if (a.getPixelAt (x, y) != b.getPixelAt (x, y))
                    {
                        if (x0 < 0) { x0 = x1 = x; y0 = y1 = y; }
                        else { x0 = juce::jmin (x0, x); x1 = juce::jmax (x1, x);
                               y0 = juce::jmin (y0, y); y1 = juce::jmax (y1, y); }
                    }
            return std::array<int, 4> { x0, x1, y0, y1 };
        };
        const auto inkText = [] (const std::array<int, 4>& ink)
        {
            return juce::String (ink[0]) + ".." + juce::String (ink[1]) + " by "
                 + juce::String (ink[2]) + ".." + juce::String (ink[3]);
        };

        Rig rig;
        rig.page.id = 41;
        rig.ed.setShowGrid (false);
        rig.ed.setShowHints (false);

        upic::Page source;
        source.id = 17;
        source.durationSec = 8.0;
        upic::Arc ghost;
        ghost.id = 8;
        ghost.mode = 0;
        ghost.waveformId = 7;
        ghost.points = { { 4.0, 370.0 } };          // one point, so no staircase exists
        source.arcs.push_back (ghost);
        std::vector<upic::Page> pages { source, rig.page };
        upic::score_render::ReferenceLayer view;
        rig.ed.setReferenceSource (&pages, &view);
        view.source = upic::score_render::ReferenceLayer::Source::page;
        view.pageId = source.id;

        const int probe = (int) std::round (rig.ed.timeToX (4.0));
        const int yDrawn = (int) std::round (rig.ed.freqToY (370.0));
        const int yPainted = (int) std::round (rig.ed.freqToY (
            upic::applyTemperament (370.0, 1, upic::kDefaultRefFreq)));

        const auto bare = render (rig.ed);
        view.onionEnabled = true;
        const auto flat = inkOf (bare, render (rig.ed));
        const int flatCentre = (flat[2] + flat[3]) / 2;
        check (flat[0] >= 0 && (flat[1] - flat[0]) <= 11 && flat[0] <= probe && flat[1] >= probe,
               "U9e a one-point ghost is stamped, not stroked",
               inkText (flat) + " about the point's column " + juce::String (probe));
        check (flat[0] >= 0 && std::abs (flatCentre - yDrawn) <= 2,
               "U9e a grain-free page stamps its dot where it was drawn",
               inkText (flat) + " against " + juce::String (yDrawn));

        pages[0].pitchGrain = 1;
        const auto stepped = inkOf (bare, render (rig.ed));
        const int steppedCentre = (stepped[2] + stepped[3]) / 2;
        check (stepped[0] >= 0 && std::abs (steppedCentre - yPainted) <= 2,
               "U9e a single-point ghost sits on the ladder its page reads",
               inkText (stepped) + " against " + juce::String (yPainted)
                   + ", drawn at " + juce::String (yDrawn));
        check (std::abs (steppedCentre - flatCentre) > 8,
               "U9e the grain moves a single-point ghost",
               juce::String (std::abs (steppedCentre - flatCentre)) + " px between "
                   + inkText (flat) + " and " + inkText (stepped));
    }

    // --- U9b: the amplitude grain on the canvas ------------------------------
    //
    // The drawn level has no axis of its own: it is the dot's radius and the
    // stroke's weight. The grain steps those, so the pressure curve reads in
    // levels rather than as a continuum.
    {
        Rig rig;
        upic::Arc arc;
        arc.id = 1;
        arc.mode = 0;
        arc.waveformId = 7;
        arc.points = { { 1.0, 440.0, 0.9f }, { 3.0, 440.0, 0.5f },
                       { 5.0, 440.0, 0.1f }, { 7.0, 440.0, 0.6f } };
        rig.page.arcs.push_back (arc);
        rig.ed.setShowGrid (false);
        rig.ed.setShowHints (false);
        rig.ed.setShowIntensity (true);

        const auto smooth = render (rig.ed);
        rig.page.ampGrain = 2;   // two levels: everything snaps to 0 or 1
        const auto grained = render (rig.ed);
        check (imageHash (grained) != imageHash (smooth),
               "U9b the amplitude grain shows on the canvas");
        rig.page.ampGrain = 0;
        check (imageHash (render (rig.ed)) == imageHash (smooth),
               "U9b clearing the amplitude grain restores the canvas");
        rig.ed.setShowIntensity (false);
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
               && upic::exactlyEqual (rig.page.durationSec, 8.0)
               && upic::exactlyEqual (rig.ed.getTimeZoom(), zoom) && upic::exactlyEqual (rig.ed.getTimeOffset(), offset),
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
                   && upic::exactlyEqual (rig.page.arcs.front().points.front().i, 0.1f),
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
                   && (int) stored.getProperty ("source", 0) == 2 && upic::exactlyEqual ((double) stored.getProperty ("opacity", 0.0), 0.5)
                   && app->modelSnapshotPublishCount() == pub && SelfTestAccess::document (*app).revision() == revision,
               "D10 onion settings round-trip without a model change or publication");

        const auto path = png.getFile().getFullPathName();
        const auto before = imageHash (render (ed));
        check (pngWritten && ed.setUnderlayFile (path) && HostTestAccess::page (*app).underlay
                   && HostTestAccess::page (*app).underlay->locked && ed.hasUnderlayImage()
                   && app->undoDepth() == undo + 1 && app->modelSnapshotPublishCount() == pub + 1,
               "D10 loading a PNG creates one locked underlay, one undo step and one publication");
        check (imageHash (render (ed)) != before, "D10 a valid underlay is drawn through the score renderer");
        {
            auto& publisher = SelfTestAccess::snapshotPublisher (*app);
            auto* snapshot = publisher.take();
            check (snapshot && snapshot->pages[(size_t) SelfTestAccess::currentPage (*app)].underlay
                       == HostTestAccess::page (*app).underlay,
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
        const auto& placed = HostTestAccess::page (*app).underlay;
        check (placed && ! placed->locked && upic::exactlyEqual (placed->opacity, 0.25)
                   && std::abs (placed->t0 - ed.xToTime (from.x)) < 1e-6
                   && std::abs (placed->f0 - ed.yToFreq (to.y)) < 1e-6
                   && app->undoDepth() == undo + 4 && app->modelSnapshotPublishCount() == pub + 4,
               "D10 unlock, opacity and placement are each one undo step and publication");
        ed.removeUnderlay();
        check (! HostTestAccess::page (*app).underlay && app->undoDepth() == undo + 5
                   && app->modelSnapshotPublishCount() == pub + 5,
               "D10 removing the underlay is one undo step and publication");
        app->undo();
        check (HostTestAccess::page (*app).underlay && ed.hasUnderlayImage(),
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

    // --- U12: the hard copy --------------------------------------------------
    {
        upic::Page page;
        page.durationSec = 4.0;
        upic::Arc a;
        a.id = 3; a.envelopeId = 5; a.channelId = 7;
        a.intensity = (float) upic::dynamics::level (4);   // one of the list's
        a.points = { { 0.5, 440.0 }, { 1.5, 660.0 } };
        upic::Arc b;
        b.id = 4; b.envelopeId = 1; b.channelId = 2;
        b.intensity = 0.53f;                               // set by hand
        b.points = { { 2.0, 220.0 }, { 3.0, 220.0 } };
        page.arcs = { a, b };

        const juce::String listing = upic::arcListing (page);
        const auto listingLines = juce::StringArray::fromLines (listing);
        check (listingLines.size() >= 3 && listingLines[2].length() == listingLines[1].length()
               && listingLines[2].containsOnly ("-"), "L19 page listing rule spans every column");

        int heads = 0;
        const char* const* names = upic::listingHeads (heads);
        // the report opens with its title; the columns are the line under it
        juce::String head;
        for (const juce::String& l : juce::StringArray::fromLines (listing))
            if (l.containsIgnoreCase ("Arc") && l.containsIgnoreCase ("Canal"))
                { head = l; break; }
        int last = -1;
        bool orderOk = heads == 6 && head.isNotEmpty();
        for (int i = 0; i < heads; ++i)
        {
            const int p = head.indexOf (juce::CharPointer_UTF8 (names[i]));
            if (p <= last) orderOk = false;
            last = p;
        }
        check (orderOk, "U12 the listing prints the machine's six columns", head);

        // one row per arc: its number, its envelope, its level as a name, its
        // start on each axis, and its channel
        check (listing.contains ("mf") && listing.contains ("53%")
                   && listing.contains ("440.0") && listing.contains ("220.0")
                   && listing.contains ("0.50"),
               "U12 each row is the arc's own label, start and channel", listing);
        int lines = 0;
        for (const juce::String& l : juce::StringArray::fromLines (listing))
            if (l.contains ("  ")) ++lines;
        check (lines >= 2, "U12 the listing has a row for every arc",
               juce::String (lines) + " ruled lines");

        upic::Page empty;
        check (upic::arcListing (empty).contains ("No arcs"),
               "U12 a page with nothing on it still prints");

        // U11: the same fields, said instead of printed - one rule for the
        // paper, the status line and the voice.
        const juce::String said = upic::arcReading (a);
        check (said.contains ("Arc 3") && said.contains ("440.0 to 660.0 Hz")
                   && said.contains ("mf") && said.contains ("channel 7")
                   && said.contains ("envelope 5"),
               "U11 an arc is said in the fields the listing prints", said);
        check (upic::arcReading (b).contains ("53%"),
               "U11 a hand-set level is said as a reading, not as a name");

        juce::Image drawing (juce::Image::ARGB, 900, 300, true);
        {
            juce::Graphics dg (drawing);
            dg.fillAll (juce::Colours::red);
        }
#if JUCE_WINDOWS
        const juce::int64 beforeSheet = peakWorkingSet();
#endif
        const juce::Image sheet = MainComponent::scoreSheetImage (page, drawing);
#if JUCE_WINDOWS
        if (const juce::int64 afterSheet = peakWorkingSet(); afterSheet > 0 && beforeSheet > 0)
            t.note ("BENCH  U12 the A4 sheet: process peak "
                    + juce::String ((double) beforeSheet / (1024.0 * 1024.0), 0)
                    + " MB before, "
                    + juce::String ((double) afterSheet / (1024.0 * 1024.0), 0)
                    + " MB after");
#endif
        check (sheet.getWidth() > 800 && sheet.getHeight() > sheet.getWidth(),
               "U12 the sheet is a page of paper, portrait",
               juce::String (sheet.getWidth()) + " x " + juce::String (sheet.getHeight()));

        // Where the drawing ends is read off the sheet rather than assumed: the
        // band it was allowed to take is taller than the band it does take, and
        // the listing has to follow the ink, not the reservation.
        int drawingBottom = 0;
        for (int y = 0; y < sheet.getHeight(); y += 2)
            for (int x = 0; x < sheet.getWidth(); x += 2)
            {
                const juce::Colour c = sheet.getPixelAt (x, y);
                if (c.getRed() > 0.7f && c.getGreen() < 0.3f) { drawingBottom = y; break; }
            }

        int red = 0, ink = 0;
        for (int y = 0; y < sheet.getHeight(); y += 2)
            for (int x = 0; x < sheet.getWidth(); x += 2)
            {
                const juce::Colour c = sheet.getPixelAt (x, y);
                if (y <= drawingBottom && c.getRed() > 0.7f && c.getGreen() < 0.3f) ++red;
                if (y > drawingBottom + 8 && c != juce::Colours::white) ++ink;
            }
        check (red > 400, "U12 the sheet carries the page as drawn",
               juce::String (red) + " sampled pixels of the drawing");
        check (ink > 20, "U12 the sheet prints the listing under the drawing",
               juce::String (ink) + " sampled pixels of ink");

        // Two centimetres of white between a drawing and its report is a margin;
        // half a page of it is a sheet that looks unfinished.
        int listRow = sheet.getHeight();
        for (int y = drawingBottom + 8; y < sheet.getHeight() && listRow == sheet.getHeight(); y += 2)
            for (int x = 60; x < sheet.getWidth() - 60; x += 2)
                if (sheet.getPixelAt (x, y) != juce::Colours::white) { listRow = y; break; }
        check (listRow - drawingBottom <= 120,
               "U12 the listing follows the drawing, not the empty band",
               juce::String (listRow - drawingBottom) + " px of white between them");

        // A sheet is read on a desk, not counted, so the run leaves it on disk
        // the way the other picture checks do: the eye gets to see the margin,
        // the header and the type, which no pixel tally can assert.
        {
            auto sheetFile = juce::File::getSpecialLocation (juce::File::tempDirectory)
                                 .getChildFile ("upic_snapshot_sheet.png");
            sheetFile.deleteFile();
            bool wrote = false;
            if (auto os = sheetFile.createOutputStream())
            {
                juce::PNGImageFormat fmt;
                wrote = fmt.writeImageToStream (sheet, *os);
                os->flush();
            }
            check (wrote && sheetFile.getSize() > 20000,
                   "U12 the sheet writes as a picture",
                   juce::String (sheetFile.getSize()) + " bytes -> "
                       + sheetFile.getFullPathName());
        }

        // --- U12b: the sheet paginates instead of shrinking -------------------
        {
            // A page from the machine is as wide as the window that drew it, and
            // a long page used to be squeezed into one band: printed at a
            // fraction of its scale, its steps cannot be read off the paper. The
            // fix cuts the drawing into bands at its own scale and hands each
            // band a sheet, and lets a listing too long for the last band run
            // onto paper of its own.
            //
            // A sheet is eight megabytes of pixels, and the run's memory ceiling
            // is measured against the whole process, so most of this row is
            // checked on the count - the same arithmetic the sheets are painted
            // from - and one run only is painted: a page too wide for the paper
            // with a listing too long for it, which needs three sheets and
            // answers every pixel question at once.
            const juce::Colour stripe[2] = { juce::Colour (0xffe8362a),
                                             juce::Colour (0xff2ad24a) };
            struct Band
            {
                int of[2] = { 0, 0 };
                int sTop = 1 << 24, sBottom = -1;    // the drawing's stripes only
            };
            // This JUCE's Colour getters hand back bytes, not 0..1 floats.
            const auto scan = [&stripe] (const juce::Image& img)
            {
                Band band;
                for (int y = 0; y < img.getHeight(); y += 3)
                {
                    for (int x = 0; x < img.getWidth(); x += 3)
                    {
                        const juce::Colour c = img.getPixelAt (x, y);
                        for (int k = 0; k < 2; ++k)
                            if (std::abs ((int) c.getRed()   - (int) stripe[k].getRed())   < 40
                                && std::abs ((int) c.getGreen() - (int) stripe[k].getGreen()) < 40
                                && std::abs ((int) c.getBlue()  - (int) stripe[k].getBlue())  < 40)
                            { ++band.of[k]; if (y < band.sTop) band.sTop = y; if (y > band.sBottom) band.sBottom = y;
                              break; }
                    }
                }
                return band;
            };
            // The foot line is ink too, so the body of the paper is scanned
            // between the band and the foot: a listing that filled the sheet
            // reaches far down it, one that fit does not.
            const auto listingBottom = [] (const juce::Image& img)
            {
                for (int y = 1640; y > 520; y -= 2)
                    for (int x = 60; x < img.getWidth() - 60; x += 2)
                        if (img.getPixelAt (x, y) != juce::Colours::white) return y;
                return 0;
            };
            const auto arcsOn = [] (upic::Page& p, int count, double step)
            {
                for (int i = 0; i < count; ++i)
                {
                    upic::Arc arc;
                    arc.id = i + 1; arc.envelopeId = (i % 8) + 1; arc.channelId = (i % 16) + 1;
                    arc.intensity = 0.5f;
                    arc.points = { { (double) i * step, 220.0 }, { (double) i * step + 0.3, 880.0 } };
                    p.arcs.push_back (arc);
                }
            };

            // Two stripes, one per band, say which band went where.
            const int slice = 900;
            juce::Image wide (juce::Image::ARGB, 2 * slice, 500, true);
            {
                juce::Graphics wg (wide);
                wg.fillAll (juce::Colours::white);
                for (int k = 0; k < 2; ++k)
                {
                    wg.setColour (stripe[k]);
                    wg.fillRect (k * slice, 0, slice, 500);
                }
            }

            // The count first, since it costs nothing: the widths and the lengths
            // that used to be squeezed are the ones that now need more paper, and
            // the ones that fitted must still need exactly one sheet.
            check (MainComponent::scoreSheetCount (page, drawing) == 1,
                   "U12b a page that fits is counted as one sheet",
                   juce::String (MainComponent::scoreSheetCount (page, drawing)) + " sheet(s)");
            check (MainComponent::scoreSheetCount (page, wide) == 2,
                   "U12b a page wider than the paper is counted as several sheets",
                   juce::String (MainComponent::scoreSheetCount (page, wide))
                       + " sheets for a " + juce::String (wide.getWidth()) + " px drawing");
            {
                upic::Page longPage;
                longPage.durationSec = 100.0;
                arcsOn (longPage, 200, 0.5);
                check (MainComponent::scoreSheetCount (longPage, drawing) >= 2,
                       "U12b a listing longer than the paper is counted onto more sheets",
                       juce::String (MainComponent::scoreSheetCount (longPage, drawing))
                           + " sheets for " + juce::String ((int) longPage.arcs.size()) + " arcs");
                check (MainComponent::scoreSheetCount (longPage, juce::Image()) >= 2,
                       "U12b a long listing on plain paper is counted onto sheets too",
                       juce::String (MainComponent::scoreSheetCount (longPage, juce::Image()))
                           + " sheets with no drawing");
            }
            {
                upic::Page bare;
                bare.durationSec = 4.0;
                check (MainComponent::scoreSheetCount (bare, juce::Image()) == 1,
                       "U12b a page with nothing on it is still one sheet");
            }

            // Now the run itself: too wide for the paper and too long for the bands,
            // so its sheets have to show both halves of the fix. Every sheet is read
            // and encoded while it is in the painter's hands, because the run paints
            // one sheet of paper over and over - which is what keeps a four-sheet
            // page from costing four sheets of memory.
            upic::Page longPage;
            longPage.durationSec = 100.0;
            arcsOn (longPage, 200, 0.5);
            int painted = 0, bandH = 0, filled = 0, rows = 0;
            int own[2] = { 0, 0 }, other[2] = { 0, 0 };
            bool lastIsPlain = false;
            long long snapBytes = 0;
            bool snapWrote = false;
#if JUCE_WINDOWS
            const juce::int64 beforeRun = peakWorkingSet();
#endif
            MainComponent::forEachScoreSheet (longPage, wide,
                [&] (const juce::Image& renderedSheet, int index, int total) -> bool
                {
                    ++painted;
                    const Band band = scan (renderedSheet);
                    if (index >= 1 && index <= 2)
                    {
                        own[index - 1] = band.of[index - 1];
                        other[index - 1] = band.of[index == 1 ? 1 : 0];
                    }
                    if (index == 1) filled = listingBottom (renderedSheet);
                    if (index == 2) bandH = band.sBottom >= 0 ? band.sBottom - band.sTop + 1 : 0;
                    if (index == total)
                    {
                        // The run's last sheet is the one that carried on without the
                        // drawing: counted here, while the paper is still the painter's
                        // to hand over, because after this call it is painted again.
                        lastIsPlain = band.of[0] == 0 && band.of[1] == 0;
                        // Rows of type in the body of the sheet, above its foot: a
                        // continuation that printed nothing leaves only its heads.
                        for (int y = 200; y < 1630; y += 2)
                        {
                            bool row = false;
                            for (int x = 60; x < renderedSheet.getWidth() - 60; x += 3)
                                if (renderedSheet.getPixelAt (x, y) != juce::Colours::white)
                                    { row = true; break; }
                            if (row) ++rows;
                        }
                        // Written here, while the paper is still in hand: this is the
                        // export path's own shape, and the run's painter clears the
                        // sheet it handed over before painting the next one.
                        auto sheetFile = juce::File::getSpecialLocation (juce::File::tempDirectory)
                                             .getChildFile ("upic_snapshot_sheet_continued.png");
                        sheetFile.deleteFile();
                        if (auto os = sheetFile.createOutputStream())
                        {
                            juce::PNGImageFormat fmt;
                            snapWrote = fmt.writeImageToStream (renderedSheet, *os);
                            os->flush();
                        }
                        snapBytes = sheetFile.getSize();
                    }
                    return true;
                });
#if JUCE_WINDOWS
            if (const juce::int64 afterRun = peakWorkingSet(); afterRun > 0 && beforeRun > 0)
                t.note ("BENCH  U12b " + juce::String (painted)
                        + " sheets of a run painted on one sheet of paper: process peak "
                        + juce::String ((double) beforeRun / (1024.0 * 1024.0), 0)
                        + " MB before, "
                        + juce::String ((double) afterRun / (1024.0 * 1024.0), 0) + " MB after");
#endif
            check (painted == MainComponent::scoreSheetCount (longPage, wide) && painted >= 3,
                   "U12b the painted run is the count it promised",
                   juce::String (painted) + " sheets painted, "
                       + juce::String (MainComponent::scoreSheetCount (longPage, wide))
                       + " counted");
            for (int k = 0; k < 2; ++k)
                check (own[k] > 400 && other[k] == 0,
                       "U12b sheet " + juce::String (k + 1) + " carries the "
                           + juce::String (k + 1) + " band of the drawing and no other",
                       juce::String (own[k]) + " own, " + juce::String (other[k]) + " foreign");
            // The old shrink-to-fit painted 500 px of drawing in about 300, because
            // the width decided the scale. The band's own height on the paper is the
            // read-out this row asked for.
            check (bandH >= 460,
                   "U12b a band prints at the drawing's own scale, not shrunk to fit",
                   juce::String (bandH) + " px of a 500 px drawing");
            check (filled > 1500,
                   "U12b the first sheet is filled before the listing continues",
                   juce::String (filled) + " px down with "
                       + juce::String ((int) longPage.arcs.size()) + " arcs");
            check (lastIsPlain, "U12b a continued sheet carries the listing, not the drawing",
                   juce::String (painted) + " sheets, its last one plain");
            check (rows >= 12, "U12b the continuation sheet carries rows of the listing",
                   juce::String (rows) + " inked rows");

            // The bytes were taken inside the run, which is where the export path
            // takes them too: see the callback above.
            check (snapWrote && snapBytes > 15000,
                   "U12b a continued sheet writes as a picture",
                   juce::String (snapBytes) + " bytes, encoded while the sheet was in hand");
        }
    }

    // --- U12: the banks on a sheet -------------------------------------------
    {
        // A sheet of bank tables is read on a desk, so the checks look for what
        // a reader looks for: is every table there, does each drawing show the
        // table's own shape and level, and when the bank is too big for the
        // page does the sheet stop and say so. One pass over the pixels answers
        // all of it: chips are counted by their item's colour, traces by the
        // sheet's ink (a dark blue-grey, unlike the pure black of the type).
        struct Stats
        {
            std::vector<int> chips;
            int ink = 0, top = 0, bottom = -1, head = 0, foot = 0;
            double mean = 0.0;
        };

        const auto scan = [] (const juce::Image& img, const std::vector<juce::Colour>& palette)
        {
            Stats s;
            s.chips.assign (palette.size(), 0);
            double sum = 0.0;
            // This JUCE's Colour getters hand back bytes, not 0..1 floats.
            for (int y = 0; y < img.getHeight(); y += 2)
            {
                const bool inHead = y < 200, inFoot = y > img.getHeight() - 100;
                for (int x = 0; x < img.getWidth(); x += 2)
                {
                    const juce::Colour c = img.getPixelAt (x, y);
                    const int r = c.getRed(), g = c.getGreen(), b = c.getBlue();
                    for (size_t k = 0; k < palette.size(); ++k)
                    {
                        const juce::Colour p = palette[k];
                        if (std::abs (r - (int) p.getRed()) < 24
                            && std::abs (g - (int) p.getGreen()) < 24
                            && std::abs (b - (int) p.getBlue()) < 24)
                        { ++s.chips[k]; break; }
                    }
                    // The trace ink is a cool near-black; the type is neutral and
                    // the rules are pale, so a dark pixel with blue over red is a
                    // drawing and nothing else on the sheet.
                    if (r < 128 && b - r >= 5)
                    {
                        ++s.ink; sum += (double) y;
                        if (s.bottom < 0) s.top = y;
                        s.bottom = y;
                    }
                    if (inHead && c != juce::Colours::white) ++s.head;
                    if (inFoot && c != juce::Colours::white) ++s.foot;
                }
            }
            if (s.ink > 0) s.mean = sum / (double) s.ink;
            return s;
        };

        const auto waveWith = [] (int id, const juce::String& name, juce::uint32 argb, int kind)
        {
            upic::Waveform w (id, name, juce::Colour (argb));
            if (kind == 1)      w.makeSaw();
            else if (kind == 2) w.makeSquare();
            else if (kind == 3) w.makeNoise ((unsigned) id);
            else                w.makeSine();
            return w;
        };
        const auto envelopeWith = [] (int id, const juce::String& name, juce::uint32 argb,
                                      std::vector<upic::EnvPoint> pts)
        {
            upic::Envelope e (id, name, juce::Colour (argb));
            e.points = pts;
            return e;
        };

        const std::vector<juce::Colour> palette { juce::Colour (0xffff5a4a),
                                                  juce::Colour (0xffa0e0a0),
                                                  juce::Colour (0xffffd060),
                                                  juce::Colour (0xffff8ad0),
                                                  juce::Colour (0xffb040ff),
                                                  juce::Colour (0xff90a0ff) };
        std::vector<upic::Waveform> waves;
        for (int i = 0; i < 4; ++i)
            waves.push_back (waveWith (i + 1, "Wave " + juce::String (i + 1),
                                       palette[(size_t) i].getARGB(), i % 4));
        std::vector<upic::Envelope> envs {
            envelopeWith (1, "Percussive", palette[4].getARGB(),
                          { { 0, 0 }, { 0.05f, 1 }, { 0.4f, 0.2f }, { 1, 0 } }),
            envelopeWith (2, "Hold", palette[5].getARGB(), { { 0, 1 }, { 1, 1 } }) };

        juce::Image bank = MainComponent::bankSheetImage (waves, envs);
        check (bank.getWidth() > 800 && bank.getHeight() > bank.getWidth()
                   && std::abs ((double) bank.getHeight() / (double) bank.getWidth()
                                - 1.4142) < 0.02,
               "U12 the bank sheet is a page of paper",
               juce::String (bank.getWidth()) + " x " + juce::String (bank.getHeight()));

        const Stats full = scan (bank, palette);
        int drawnWaves = 0, drawnEnvs = 0;
        for (size_t i = 0; i < waves.size(); ++i) if (full.chips[i] > 8) ++drawnWaves;
        for (size_t i = 0; i < envs.size(); ++i)  if (full.chips[4 + i] > 8) ++drawnEnvs;
        check (drawnWaves == (int) waves.size(), "U12 the bank sheet draws every waveform",
               juce::String (drawnWaves) + " of " + juce::String ((int) waves.size()));
        check (drawnEnvs == (int) envs.size(), "U12 the bank sheet draws every envelope",
               juce::String (drawnEnvs) + " of " + juce::String ((int) envs.size()));
        check (full.ink > 400 && full.bottom - full.top > 40,
               "U12 the bank sheet draws the tables, not just their frames",
               juce::String (full.ink) + " ink, "
                   + juce::String (full.bottom - full.top) + " px of rows covered");

        // The same rule the page sheet follows: a sheet is read by an eye, so
        // the run leaves it on disk beside it. Then it lets it go - the WP10
        // ceiling reads the process's whole high-water mark, and these sheets
        // are eight megabytes apiece.
        {
            auto sheetFile = juce::File::getSpecialLocation (juce::File::tempDirectory)
                                 .getChildFile ("upic_snapshot_banks.png");
            sheetFile.deleteFile();
            bool wrote = false;
            if (auto os = sheetFile.createOutputStream())
            {
                juce::PNGImageFormat fmt;
                wrote = fmt.writeImageToStream (bank, *os);
                os->flush();
            }
            check (wrote && sheetFile.getSize() > 20000,
                   "U12 the bank sheet writes as a picture",
                   juce::String (sheetFile.getSize()) + " bytes -> "
                       + sheetFile.getFullPathName());
        }
        const int bankW = bank.getWidth(), bankH = bank.getHeight();
        bank = {};

        // The table's numbers have to survive onto the paper: a full-cycle wave
        // and a whisper of one are different objects, and a sheet that drew
        // both as a line in a box would tell a child nothing.
        std::vector<upic::Waveform> loud { waveWith (1, "Full", 0xffff5a4a, 0) };
        std::vector<upic::Waveform> quiet = loud;
        for (auto& sm : quiet[0].samples) sm *= 0.02f;
        const Stats stLoud = scan (MainComponent::bankSheetImage (loud, {}), {});
        const Stats stQuiet = scan (MainComponent::bankSheetImage (quiet, {}), {});
        check (stLoud.bottom - stLoud.top > 60 && stQuiet.bottom - stQuiet.top < 15,
               "U12 the bank sheet traces the table's own amplitude",
               juce::String (stLoud.bottom - stLoud.top) + " px against "
                   + juce::String (stQuiet.bottom - stQuiet.top) + " px");

        // An envelope is a level over the arc's life, so where the line sits on
        // the paper is the whole content of the table.
        std::vector<upic::Envelope> high { envelopeWith (1, "Open", 0xffb040ff,
                                                         { { 0, 1 }, { 1, 1 } }) };
        std::vector<upic::Envelope> low { envelopeWith (1, "Shut", 0xffb040ff,
                                                        { { 0, 0 }, { 1, 0 } }) };
        const Stats stHigh = scan (MainComponent::bankSheetImage ({}, high), {});
        const Stats stLow = scan (MainComponent::bankSheetImage ({}, low), {});
        check (stHigh.ink > 20 && stLow.ink > 20 && stLow.mean - stHigh.mean > 60.0,
               "U12 the bank sheet places an envelope by its level",
               juce::String (stHigh.mean, 1) + " against " + juce::String (stLow.mean, 1));

        // The machine's bank held eight waves; a piece can hold more than one
        // sheet's grid. Since U12c the overflow continues on the next sheet rather
        // than being counted in a sentence, so the first sheet still has to stop
        // above its footer - and the run has to carry what it left off.
        std::vector<upic::Waveform> many;
        std::vector<juce::Colour> manyPalette;
        {
            // The lead sheet is counted by the loose scan that reads the rest of the page,
            // and that scan stops at the first palette colour within 24 of a pixel's bytes -
            // so colours that sit near one another, or near the white paper, report one chip
            // twice and lose another. The first palette here (red over the bytes of the index)
            // put three chips near the paper, the second spread hues nine degrees apart and
            // lost twenty-three items to its own neighbours. So walk a grid at 48-byte steps
            // and take a colour only when it is 24 clear, in at least one channel, of every
            // colour the sheet already spends pixels on: the paper, the type, the two rules,
            // the ink, and the two envelope chips.
            const std::vector<juce::Colour> structural {
                juce::Colour (0xffffffff), juce::Colour (0xff000000),
                juce::Colour (0xffb7b7b7), juce::Colour (0xffcccccc),
                juce::Colour (0xff22252b), palette[4], palette[5] };
            const auto near = [] (const juce::Colour& a, const juce::Colour& b)
            {
                return std::abs ((int) a.getRed()   - (int) b.getRed())   < 24
                    && std::abs ((int) a.getGreen() - (int) b.getGreen()) < 24
                    && std::abs ((int) a.getBlue()  - (int) b.getBlue())  < 24;
            };
            for (int i = 0; i < 125 && (int) manyPalette.size() < 40; ++i)
            {
                const juce::Colour c = juce::Colour::fromRGB (
                    (juce::uint8) (40 + 48 * (i % 5)),
                    (juce::uint8) (40 + 48 * ((i / 5) % 5)),
                    (juce::uint8) (40 + 48 * (i / 25)));
                bool taken = false;
                for (const juce::Colour& p : structural)
                    taken = taken || near (c, p);
                for (const juce::Colour& p : manyPalette)
                    taken = taken || near (c, p);
                if (taken)
                    continue;
                const int n = (int) manyPalette.size() + 1;
                many.push_back (waveWith (n, "W" + juce::String (n), c.getARGB(), (n - 1) % 4));
                manyPalette.push_back (c);
            }
        }
        juce::Image over = MainComponent::bankSheetImage (many, envs);
        const Stats stOver = scan (over, manyPalette);
        int seen = 0;
        for (const int n : stOver.chips) if (n > 8) ++seen;
        check (over.getWidth() == bankW && over.getHeight() == bankH
                   && seen >= 6 && seen < (int) many.size(),
               "U12 an overfull bank leads with one sheet of the grid",
               juce::String (seen) + " of " + juce::String ((int) many.size()) + " drawn");
        check (stOver.chips.back() <= 2 && stOver.bottom < over.getHeight() - 100,
               "U12 the bank sheet stops above its footer",
               juce::String (stOver.chips.back()) + " chips of the last wave, ink to row "
                   + juce::String (stOver.bottom));

        // U12c: the rest of the bank is on paper, not in a footnote. Every item is
        // looked for across the whole run by its own chip, so a sheet that carried
        // an item twice (the reused paper showing through) or lost one fails here.
        // Telling the sheets apart cannot use the tolerant scan: a chip is a rounded
        // thirteen-pixel square, so its rim is a blend of the item's colour with the
        // paper, and a blend of one chip can fall inside 24 bytes of a different
        // chip that is not on that sheet - which reported three items on two sheets
        // each while losing none. The sheet is a lossless image held in memory here,
        // so the honest count is the byte-exact one: an item's own colour appears on
        // one sheet and nowhere else on the page.
        const auto exactChips = [] (const juce::Image& img,
                                    const std::vector<juce::Colour>& colours)
        {
            std::vector<int> hits (colours.size(), 0);
            for (int y = 0; y < img.getHeight(); y += 2)
                for (int x = 0; x < img.getWidth(); x += 2)
                {
                    const juce::uint32 argb = img.getPixelAt (x, y).getARGB();
                    for (size_t k = 0; k < colours.size(); ++k)
                        if (argb == colours[k].getARGB()) ++hits[k];
                }
            return hits;
        };
        const int need = MainComponent::bankSheetCount (many, envs);
        check (need >= 2 && MainComponent::bankSheetCount (waves, envs) == 1
                   && MainComponent::bankSheetCount ({}, {}) == 1,
               "U12c the banks count their sheets before painting them",
               juce::String (need) + " for 40 waves, 1 for four");

        std::vector<juce::Colour> allPalette (manyPalette);
        allPalette.push_back (palette[4]);
        allPalette.push_back (palette[5]);

        int painted = 0, sized = 0, footed = 0, wrongTotal = 0;
        int firstFoot = 0, lastBottom = 0;
        std::vector<int> onSheets (allPalette.size(), 0);
        std::vector<juce::String> onWhich (allPalette.size());
#if JUCE_WINDOWS
        const juce::int64 beforeBank = peakWorkingSet();
#endif
        MainComponent::forEachBankSheet (many, envs,
            [&] (const juce::Image& sheet, int index, int total) -> bool
            {
                ++painted;
                if (total != need) ++wrongTotal;
                if (sheet.getWidth() == bankW && sheet.getHeight() == bankH) ++sized;
                const Stats st = scan (sheet, {});
                const std::vector<int> hits = exactChips (sheet, allPalette);
                for (size_t k = 0; k < hits.size() && k < onSheets.size(); ++k)
                {
                    if (hits[k] <= 6) continue;
                    ++onSheets[k];
                    onWhich[k] = onWhich[k].isEmpty() ? juce::String (index)
                                                      : onWhich[k] + ", " + juce::String (index);
                }
                if (st.foot > 0) ++footed;
                if (index == 1) firstFoot = st.foot;
                if (index == total) lastBottom = st.bottom;
                return true;
            });
#if JUCE_WINDOWS
        const juce::int64 afterBank = peakWorkingSet();
#endif

        int once = 0, twice = 0, missed = 0;
        juce::String whichTwice;
        for (size_t k = 0; k < onSheets.size(); ++k)
        {
            if (onSheets[k] == 1) ++once;
            else if (onSheets[k] > 1)
            {
                ++twice;
                if (whichTwice.isEmpty())
                    whichTwice = "item " + juce::String ((int) k) + " on sheets "
                               + onWhich[k];
            }
            else ++missed;
        }
        check (painted == need && wrongTotal == 0 && sized == painted,
               "U12c the bank run paints the sheets it counted",
               juce::String (painted) + " painted of " + juce::String (need)
                   + " counted, " + juce::String (sized) + " of them A4");
        check (once == (int) allPalette.size() && twice == 0 && missed == 0,
               "U12c every bank item is drawn on exactly one sheet",
               juce::String (once) + " once, " + juce::String (twice) + " twice, "
                   + juce::String (missed) + " missing"
                   + (whichTwice.isNotEmpty() ? " - " + whichTwice : juce::String()));
        check (footed == painted && lastBottom < bankH - 100,
               "U12c every bank sheet foots itself and stops short of the edge",
               juce::String (footed) + " footed, last ink to row " + juce::String (lastBottom));

        // The footline grew by "sheet 1 of n", which is what a stack on the desk
        // needs and the old single sheet did not have: more type in the foot band.
        check (firstFoot > full.foot + 20, "U12c the first sheet's foot says which sheet it is",
               juce::String (firstFoot) + " pixels of footer against "
                   + juce::String (full.foot));

#if JUCE_WINDOWS
        t.note ("BENCH  U12c " + juce::String (painted)
                + " bank sheets painted on one sheet of paper: process peak "
                + juce::String ((double) beforeBank / (1024.0 * 1024.0), 1) + " -> "
                + juce::String ((double) afterBank / (1024.0 * 1024.0), 1) + " MB");
#endif

        over = {};
        {
            std::vector<upic::Waveform> none;
            std::vector<upic::Envelope> noenvs;
            const juce::Image blank = MainComponent::bankSheetImage (none, noenvs);
            const Stats stBlank = scan (blank, {});
            check (stBlank.head > 20 && stBlank.ink == 0 && stBlank.foot > 5,
                   "U12 an empty bank still prints a sheet",
                   juce::String (stBlank.head) + " pixels of heading");
        }

        // --- U12d: the booklet as a file a printer and a person can both take --
        //
        // JUCE 8 has no PDF writer, so the container is written in the host and
        // checked here from the bytes out. The driver is the real one - the bank
        // run's sheets - because what the container has to get right is the
        // relationship between the pages that arrived and the table that points
        // at them, and that is the same however the paper was painted.
        const MainComponent::SheetDriver bankBook =
            [&] (const std::function<bool (const juce::Image&, int, int)>& onSheet)
            { MainComponent::forEachBankSheet (many, envs, onSheet); };

        const auto bookOf = [] (const juce::MemoryBlock& b) -> std::string
        {
            return { static_cast<const char*> (b.getData()), b.getSize() };
        };
        const auto countIn = [] (const std::string& hay, const std::string& needle)
        {
            int n = 0;
            for (size_t p = hay.find (needle); p != std::string::npos;
                 p = hay.find (needle, p + 1)) ++n;
            return n;
        };

        // A classic cross-reference table is the part a hand-written container
        // gets wrong, and it is wrong silently: a viewer that cannot trust the
        // table rebuilds the file by scanning, which is slow and often lossy. So
        // every entry is followed back to the object it claims to point at.
        struct Xref
        {
            size_t at = 0;
            int size = 0, entries = 0, stray = 0;
        };
        const auto readXref = [&bookOf] (const juce::MemoryBlock& b)
        {
            Xref x;
            const std::string book = bookOf (b);
            const size_t sx = book.rfind ("startxref");
            if (sx == std::string::npos) return x;

            size_t p = sx + 9;
            while (p < book.size() && (book[p] == '\n' || book[p] == '\r' || book[p] == ' ')) ++p;
            size_t q = p;
            while (q < book.size() && book[q] >= '0' && book[q] <= '9') ++q;
            if (q == p) return x;
            x.at = (size_t) std::stoull (book.substr (p, q - p));

            if (book.compare (x.at, 7, "xref\n0 ") != 0) return x;
            size_t r = x.at + 7;
            while (r < book.size() && book[r] >= '0' && book[r] <= '9') ++r;
            x.size = std::stoi (book.substr (x.at + 7, r - (x.at + 7)));

            const size_t table = x.at + 7 + (r - (x.at + 7)) + 1;   // past the newline
            for (int k = 1; k < x.size; ++k)
            {
                if (table + 20 * (size_t) k + 20 > book.size()) { ++x.stray; continue; }
                const std::string row = book.substr (table + 20 * (size_t) (k - 1) + 20, 20);
                ++x.entries;
                const std::string head = std::to_string (k) + " 0 obj";
                const size_t off = (size_t) std::stoull (row.substr (0, 10));
                if (row.substr (11, 5) != "00000" || row.compare (17, 2, "n ") != 0
                    || book.compare (off, head.size(), head) != 0) ++x.stray;
            }
            return x;
        };

        // MediaBox is in points; the sheet is in pixels at 150 to the inch. The
        // numbers are read back rather than matched as text so the check is about
        // the conversion and not about how many decimals the formatter chose.
        const auto mediaBoxOf = [&bookOf] (const juce::MemoryBlock& b, double& w, double& h)
        {
            const std::string book = bookOf (b);
            const std::string head = "/MediaBox [0 0 ";
            const size_t at = book.find (head);
            if (at == std::string::npos) return false;
            size_t p = at + head.size();   // the width is what follows the box's own zeros
            const auto number = [&book, &p]
            {
                const size_t s = p;
                while (p < book.size() && ((book[p] >= '0' && book[p] <= '9') || book[p] == '.')) ++p;
                return p > s ? std::stod (book.substr (s, p - s)) : -1.0;
            };
            w = number();
            while (p < book.size() && book[p] == ' ') ++p;
            h = number();
            return w > 0 && h > w;
        };

        juce::MemoryBlock pdf;
        juce::String pdfError;
#if JUCE_WINDOWS
        const juce::int64 beforeBook = peakWorkingSet();
#endif
        const int pages = MainComponent::bookToPdf (bankBook, "UPIC test booklet", pdf, pdfError);
#if JUCE_WINDOWS
        const juce::int64 afterBook = peakWorkingSet();
#endif
        const std::string book = bookOf (pdf);
        const Xref x = readXref (pdf);

        check (pages == need && pdfError.isEmpty() && pages >= 2,
               "U12d the booklet writes a page for every sheet the run painted",
               juce::String (pages) + " page(s) from " + juce::String (need)
                   + " sheets" + (pdfError.isNotEmpty() ? " - " + pdfError : juce::String()));
        // Both ends are said in bytes, and the counts come off the strings being
        // looked for rather than from typing: a header whose needle is ten bytes and
        // whose count is eight fails as a broken file while the file is fine.
        const std::string headMark = "%PDF-1.4\n%";
        const std::string tailMark = "\n%%EOF\n";
        check (book.size() > headMark.size() + tailMark.size()
                   && book.compare (0, headMark.size(), headMark) == 0
                   && book.compare (book.size() - tailMark.size(), tailMark.size(), tailMark) == 0,
               "U12d the booklet is a PDF that says so at both ends",
               juce::String ((juce::int64) book.size()) + " bytes of file");
        check (x.entries == x.size - 1 && x.stray == 0 && x.entries > 3 * pages,
               "U12d every cross-reference entry points at the object it numbers",
               juce::String (x.entries) + " entries of " + juce::String (x.size)
                   + ", " + juce::String (x.stray) + " not where they said");
        check (countIn (book, "/Type /Page ") == pages
                   && countIn (book, "/Type /Pages ") == 1
                   && countIn (book, "/Count " + std::to_string (pages)) == 1,
               "U12d the page tree holds the pages the booklet has",
               juce::String (countIn (book, "/Type /Page ")) + " page(s) under one tree");

        double boxW = 0, boxH = 0;
        const bool boxed = mediaBoxOf (pdf, boxW, boxH);
        check (boxed && std::abs (boxW - 1240.0 * 72.0 / 150.0) < 0.02
                   && std::abs (boxH - 1754.0 * 72.0 / 150.0) < 0.02,
               "U12d a page is the sheet's own A4, said in points",
               juce::String (boxW, 2, false) + " x " + juce::String (boxH, 2, false) + " pt");
        check (countIn (book, "/Width 1240 /Height 1754") == pages
                   && countIn (book, "/ColorSpace /DeviceRGB /BitsPerComponent 8") == pages,
               "U12d each page carries the whole sheet at its own size",
               juce::String (countIn (book, "/Width 1240 /Height 1754")) + " image(s)");

        // A stream has to say how long it is, and mean it: a length that lies
        // swallows whatever object comes next. Both kinds are counted - the paper
        // and the one line of drawing operators that places it on the page.
        int streams = 0, lying = 0;
        for (size_t p = book.find ("/Length "); p != std::string::npos;
             p = book.find ("/Length ", p + 1))
        {
            const size_t s = p + 8;
            size_t q = s;
            while (q < book.size() && book[q] >= '0' && book[q] <= '9') ++q;
            if (q == s) continue;
            const size_t claimed = (size_t) std::stoull (book.substr (s, q - s));

            const size_t data = book.find ("stream\n", q);
            const size_t end = data == std::string::npos ? std::string::npos
                                                         : book.find ("\nendstream", data + 7);
            if (data == std::string::npos || end == std::string::npos) continue;
            ++streams;
            if (end - (data + 7) != claimed) ++lying;
        }
        check (streams == 2 * pages && lying == 0,
               "U12d every stream is the length its dictionary claims",
               juce::String (streams) + " stream(s), " + juce::String (lying) + " miscounted");

        // A sheet is six and a half megabytes of pixels. That a booklet of several
        // arrives under a tenth of one of them is the argument for carrying it here
        // instead of handing the user a folder of images to assemble by hand.
        const size_t rawOne = (size_t) 1240 * 1754 * 3;
        check (pdf.getSize() < (size_t) pages * rawOne / 10,
               "U12d the booklet is carried, not the raster",
               juce::String ((double) pdf.getSize() / (1024.0 * 1024.0), 2)
                   + " MB of file for "
                   + juce::String ((double) ((size_t) pages * rawOne) / (1024.0 * 1024.0), 1)
                   + " MB of paper");

        // The container round-trips. These bytes are read back by a second, separate
        // reading of the same filter - an encoder and a decoder agree only if both
        // understand the codes - against pixels sampled off the first sheet while it
        // was still in the painter's hand. A lattice rather than every pixel, because
        // one raster is six and a half megabytes and this is the suite that measures
        // the process. The step is not a divisor of either side, so the samples walk
        // across the paper rather than up and down one column.
        const int step = 29;
        std::vector<size_t> want;
        std::vector<juce::uint8> seenRGB;
        juce::MemoryBlock proof;
        juce::String proofError;
        const int proofPages = MainComponent::bookToPdf (
            [&] (const std::function<bool (const juce::Image&, int, int)>& on)
            {
                MainComponent::forEachBankSheet (many, envs,
                    [&] (const juce::Image& sheet, int index, int total) -> bool
                    {
                        if (index == 1)
                            for (int y = 0; y < sheet.getHeight(); y += step)
                                for (int scanX = 0; scanX < sheet.getWidth(); scanX += step)
                                {
                                    const juce::Colour c = sheet.getPixelAt (scanX, y);
                                    const size_t base = ((size_t) y * 1240 + (size_t) scanX) * 3;
                                    want.push_back (base);
                                    want.push_back (base + 1);
                                    want.push_back (base + 2);
                                    seenRGB.push_back ((juce::uint8) c.getRed());
                                    seenRGB.push_back ((juce::uint8) c.getGreen());
                                    seenRGB.push_back ((juce::uint8) c.getBlue());
                                }
                        return on (sheet, index, total);
                    });
            }, "UPIC proof booklet", proof, proofError);

        const std::string pb = bookOf (proof);
        const size_t s0 = pb.find ("stream\n");
        const size_t e0 = s0 == std::string::npos ? std::string::npos
                                                  : pb.find ("\nendstream", s0 + 7);
        size_t pos = 0, ci = 0;
        int wrongRGB = 0;
        const auto emitByte = [&] (const juce::uint8 v)
        {
            if (ci < want.size() && want[ci] == pos) { if (seenRGB[ci] != v) ++wrongRGB; ++ci; }
            ++pos;
        };
        if (s0 != std::string::npos && e0 != std::string::npos)
            for (size_t p = s0 + 7; p < e0;)
            {
                const int code = (unsigned char) pb [p++];
                if (code == 128) break;
                if (code < 128)
                    for (int k = 0; k <= code && p < e0; ++k) emitByte ((juce::uint8) pb [p++]);
                else
                {
                    const juce::uint8 v = (juce::uint8) pb [p++];
                    for (int k = 0; k < 257 - code; ++k) emitByte (v);
                }
            }
        check (proofPages == pages && pos == (size_t) 1240 * 1754 * 3
                   && ci == want.size() && wrongRGB == 0,
               "U12d the page's pixels are the sheet's pixels",
               juce::String ((juce::int64) ci) + " of " + juce::String ((juce::int64) want.size())
                   + " sampled bytes came back, " + juce::String (wrongRGB)
                   + " of them wrong, " + juce::String ((juce::int64) pos) + " bytes of raster");

        // A title is free text and a PDF literal ends at its bracket, so the name
        // the app could hand over - a piece's, with brackets in it - is written
        // where a viewer will read it back rather than where it breaks the file.
        juce::MemoryBlock escaped;
        juce::String escError;
        MainComponent::bookToPdf ([&] (const std::function<bool (const juce::Image&, int, int)>& on)
            { on (bank, 1, 1); }, "A (test) \\ book", escaped, escError);
        check (countIn (bookOf (escaped), "/Title (A \\(test\\) \\\\ book)") == 1,
               "U12d a title's own brackets cannot end its string",
               juce::String ((int) escaped.getSize()) + " bytes");

        // A run stopped partway is a shorter booklet, not a broken one: the tree is
        // written from the sheets that arrived rather than from the number the
        // caller had counted, which is the only promise this route can keep.
        juce::MemoryBlock part;
        juce::String partError;
        const int partPages = MainComponent::bookToPdf
            ([&] (const std::function<bool (const juce::Image&, int, int)>& on)
            {
                int observedCount = 0;
                MainComponent::forEachBankSheet (many, envs,
                    [&] (const juce::Image& sheet, int index, int) -> bool
                    { return ++observedCount <= 2 ? on (sheet, index, 99) : false; });
            }, "Part", part, partError);
        const Xref px = readXref (part);
        check (partPages == 2 && countIn (bookOf (part), "/Type /Page ") == 2
                   && px.stray == 0 && px.entries == px.size - 1,
               "U12d a booklet stopped halfway is still a whole PDF",
               juce::String (partPages) + " page(s), " + juce::String (px.stray)
                   + " entry out of place");

        // And one sheet, which is what the route was before there was a route.
        juce::MemoryBlock one;
        juce::String oneError;
        const int onePages = MainComponent::bookToPdf (
            [] (const std::function<bool (const juce::Image&, int, int)>& on)
            { MainComponent::forEachBankSheet ({}, {}, on); }, "One", one, oneError);
        const Xref ox = readXref (one);
        check (onePages == 1 && oneError.isEmpty() && ox.stray == 0
                   && countIn (bookOf (one), "/Type /Page ") == 1,
               "U12d a single sheet writes as a one page book",
               juce::String (onePages) + " page of " + juce::String ((int) one.getSize())
                   + " bytes");

        // Written out, because the file is the deliverable and a suite that never
        // opens it in a viewer would not know if it read.
        const juce::File bookFile = juce::File::getSpecialLocation (juce::File::tempDirectory)
                                        .getChildFile ("upic_snapshot_book.pdf");
        bookFile.deleteFile();
        bool bookWrote = false;
        if (auto os = bookFile.createOutputStream())
        {
            os->write (pdf.getData(), pdf.getSize());
            os->flush();
            bookWrote = true;
        }
        check (bookWrote && bookFile.getSize() == (juce::int64) pdf.getSize(),
               "U12d the booklet leaves the app as one file",
               bookFile.getFullPathName() + " - " + juce::String (bookFile.getSize())
                   + " bytes on disk");

#if JUCE_WINDOWS
        if (afterBook > 0 && beforeBook > 0)
            t.note ("BENCH  U12d " + juce::String (pages)
                    + " pages of booklet built while the run held one sheet of paper: "
                    "process peak "
                    + juce::String ((double) beforeBook / (1024.0 * 1024.0), 1) + " -> "
                    + juce::String ((double) afterBook / (1024.0 * 1024.0), 1) + " MB, "
                    + juce::String ((double) pdf.getSize() / 1024.0, 1) + " kB of file");
#endif
    }

    // ------------------------------------------------------------ U8: the tableau
    //
    // The piece has never had a length. Every view asks one page how long it
    // is; nothing asked the piece. U8's kernel is that question and the two
    // that follow it - which page a moment of the piece falls in, and where
    // that moment is on the screen - and the band is the first thing that draws
    // them. These checks are the whole of the fidelity claim: the surface is
    // continuous, the joins are said, and a moment keeps its place when it
    // leaves the page it started in.
    {
        using upic::tableau::Tableau;

        Tableau tb;
        tb.setDurations ({ 12.0, 8.0, 5.0 });
        check (tb.pageCount () == 3 && std::abs (tb.durationSec() - 25.0) < 1e-9,
               "U8 the pages add up to one length",
               juce::String (tb.pageCount ()) + " page(s), " + juce::String (tb.durationSec (), 2) + " s");

        check (std::abs (tb.pageStartSec (1) - 12.0) < 1e-9
                   && std::abs (tb.pageEndSec (2) - 25.0) < 1e-9,
               "U8 a page begins where the piece says",
               "page 2 at " + juce::String (tb.pageStartSec (1), 2)
                   + " s, page 3 ends at " + juce::String (tb.pageEndSec (2), 2) + " s");

        const auto early = tb.placementOf (3.0);
        check (early.page == 0 && std::abs (early.localSec - 3.0) < 1e-9 && early.inside,
               "U8 a moment says which page it is in",
               "t=3 -> page " + juce::String (early.page + 1) + ", "
                   + juce::String (early.localSec, 2) + " s into it");

        const auto join = tb.placementOf (12.0);
        check (join.page == 1 && std::abs (join.localSec) < 1e-9,
               "U8 a join belongs to the page it opens",
               "t=12 -> page " + juce::String (join.page + 1) + " at "
                   + juce::String (join.localSec, 3) + " s");

        const auto last = tb.placementOf (25.0);
        check (last.page == 2 && std::abs (last.localSec - 5.0) < 1e-9 && last.inside,
               "U8 the last page holds the piece's end",
               "t=25 -> page " + juce::String (last.page + 1) + ", "
                   + juce::String (last.localSec, 2) + " s in");

        const auto past = tb.placementOf (26.0);
        check (! past.inside && past.page == 2 && std::abs (past.localSec - 5.0) < 1e-9,
               "U8 a moment past the piece is said past",
               "t=26 inside=" + juce::String (past.inside ? "yes" : "no"));

        double worst = 0.0;
        for (double timeSec = 0.0; timeSec <= 25.0001; timeSec += 0.25)
        {
            const auto pl = tb.placementOf (timeSec);
            worst = std::max (worst, std::abs (tb.pieceTime (pl.page, pl.localSec) - timeSec));
        }
        check (worst < 1e-9, "U8 out of the piece into a page and back is the same moment",
               juce::String (worst, 12) + " s adrift over 101 moments");

        Tableau thin;
        thin.setDurations ({ 10.0, 0.0, 10.0 });
        check (std::abs (thin.durationSec () - 20.0) < 1e-9
                   && thin.placementOf (10.0).page == 2 && thin.joinTimes ().size () == 1,
               "U8 a page of no length takes no time and no join",
               juce::String (thin.durationSec (), 1) + " s, "
                   + juce::String ((int) thin.joinTimes ().size ()) + " join(s) of 2 boundaries");

        const auto across = tb.pagesBetween (11.0, 21.0);
        check (across.size () == 3 && across.front () == 0 && across.back () == 2,
               "U8 a span names every page it runs over",
               juce::String ((int) across.size ()) + " page(s) from 11 s to 21 s");

        const auto insideOne = tb.pagesBetween (13.0, 14.0);
        check (insideOne.size () == 1 && insideOne.front () == 1,
               "U8 a span inside a page names one page",
               juce::String ((int) insideOne.size ()) + " page");

        Tableau bare;
        check (bare.pageCount () == 0 && upic::exactlyEqual (bare.durationSec (), 0.0)
                   && bare.placementOf (1.0).page == -1 && ! bare.placementOf (1.0).inside
                   && std::isfinite (bare.timeToX (1.0, 0.0f, 100.0f)),
               "U8 no pages is a piece of no length, not a broken axis",
               juce::String (bare.durationSec (), 1) + " s, placement "
                   + juce::String (bare.placementOf (1.0).page));

        const float zoomed = tb.timeToX (9.0, 10.0f, 400.0f, 4.0, 5.0);
        check (std::abs (tb.xToTime (zoomed, 10.0f, 400.0f, 4.0, 5.0) - 9.0) < 1e-6,
               "U8 the axis round-trips through pixels at a zoom and a scroll",
               juce::String (zoomed, 1) + " px back to "
                   + juce::String (tb.xToTime (zoomed, 10.0f, 400.0f, 4.0, 5.0), 3) + " s");

        // ---- the band, seen
        const juce::Colour headInk = juce::Colour (upic::score_chrome_theme::look().playhead);
        const juce::Colour joinInk = juce::Colour (upic::score_grid_theme::look().strongLine);
        const juce::Colour markInk = juce::Colour (upic::score_chrome_theme::look().workspaceMark);
        const juce::Colour labelInk = juce::Colour (upic::score_grid_theme::look().label);

        auto paintOf = [] (juce::Component& c) {
            juce::Image img (juce::Image::RGB, std::max (1, c.getWidth ()),
                             std::max (1, c.getHeight ()), true);
            juce::Graphics g (img);
            c.paint (g);
            return img;
        };

        TableauStrip strip;
        strip.setSize (300, TableauStrip::kIdealHeight);
        strip.setDurations ({ 10.0, 10.0 });
        strip.setPlayingPage (0);
        double head = 0.0;
        strip.setLocalTimeSource ([&head]{ return head; });
        head = 15.0;   // the transport's own read-out, past the page it was on
        const auto plot = strip.plotRect();
        const float px = strip.playheadX();
        check (px > plot.getX () + plot.getWidth () * 0.65f && px <= plot.getRight (),
               "U8 the band keeps a moment in the page it crossed into",
               "the canvas would drop this playhead (ScoreRenderer.cpp:903); the band put it at "
                   + juce::String (px, 1) + " px of " + juce::String (plot.getWidth (), 0) + " px");

        const juce::Image seen = paintOf (strip);
        const int midY = (int) ((plot.getY () + plot.getBottom ()) * 0.5f);
        check (at (seen, (int) px, midY) == headInk,
               "U8 the band paints the moment where it placed it",
               "pixel at " + juce::String ((int) px) + "," + juce::String (midY));

        const auto joins = strip.joinXs ();
        check (joins.size () == 1 && at (seen, (int) joins[0], (int) plot.getY () + 2) == joinInk,
               "U8 the join between two pages is drawn once, on the axis",
               juce::String ((int) joins.size ()) + " join(s) for 2 pages, at "
                   + (joins.empty () ? juce::String ("nowhere") : juce::String (joins[0], 1)) + " px");

        check (countColour (seen, markInk) > 0,
               "U8 the page the transport plays is marked on the band",
               juce::String (countColour (seen, markInk)) + " px of the workspace's own mark");

        TableauStrip empty;
        empty.setSize (300, TableauStrip::kIdealHeight);
        const juce::Image blank = paintOf (empty);
        check (countColour (blank, headInk) == 0 && countColour (blank, joinInk) == 0,
               "U8 a band with no piece paints a surface and no axis",
               juce::String (countColour (blank, headInk)) + " head, "
                   + juce::String (countColour (blank, joinInk)) + " join px");

        // A band is read at a glance, not counted, so the run leaves one on disk
        // the way the sheets do: unequal pages, the second one playing, the head
        // six seconds into it. No pixel tally says whether the digits collide
        // with the joins or whether the alternation reads as surfaces.
        {
            TableauStrip shown;
            shown.setSize (632, TableauStrip::kIdealHeight);
            shown.setDurations ({ 12.0, 8.0, 5.0 });
            shown.setPlayingPage (1);
            double intoPage = 0.0;
            shown.setLocalTimeSource ([&intoPage]{ return intoPage; });
            intoPage = 6.0;   // the source is the playing page's, so 18 s of the piece
            const juce::Image band = paintOf (shown);
            auto bandFile = juce::File::getSpecialLocation (juce::File::tempDirectory)
                                .getChildFile ("upic_snapshot_tableau.png");
            bandFile.deleteFile();
            bool wrote = false;
            if (auto os = bandFile.createOutputStream())
            {
                juce::PNGImageFormat fmt;
                wrote = fmt.writeImageToStream (band, *os);
                os->flush();
            }
            // A ten-point digit is never fully opaque on one pixel, so the label's
            // ink is counted within 48 rather than matched: the band's own fills sit
            // further from it than that, and so do the mark's green and the head's red.
            const int digits = countNear (band, labelInk, 48);
            const int heads = countColour (band, headInk);
            // A band is three flat rectangles and four lines, so its PNG is small on
            // purpose - the ink counts are what prove it painted, the byte floor only
            // proves the file is not a stub.
            check (wrote && bandFile.getSize () > 300 && digits > 0 && heads > 0,
                   "U8 the band writes as a picture with its page digits",
                   juce::String ((long long) bandFile.getSize ()) + " bytes, "
                       + juce::String (digits) + " px of digit ink, "
                       + juce::String (heads) + " px of playhead at "
                       + juce::String (band.getWidth ()) + "x" + juce::String (band.getHeight ()));
        }

        // ---- the band, heard
        //
        // The strip is the only place that knows the piece has a length, and a
        // reader cannot glance at a band. The headless suite cannot ask a
        // component for its accessibility handler (the answer is nullptr without
        // a window handle), so these test the sentence builder and the live
        // title, exactly as U11's canvas checks do.
        {
            const auto said = upic::tableau::pieceReading (tb, 1);
            check (said.contains ("3 pages") && said.contains ("25.0 seconds in all"),
                   "U8 the band says how many pages the piece has and how long it is",
                   said);

            Tableau lone;
            lone.setDurations ({ 6.0 });
            const auto onePage = upic::tableau::pieceReading (lone, -1);
            check (onePage.contains ("1 page,") && ! onePage.contains ("1 pages")
                       && onePage.contains ("6.0 seconds in all"),
                   "U8 a piece of one page is not called pages",
                   onePage);

            check (said.contains ("page 2 playing") && said.contains ("8.0 seconds from 12.0"),
                   "U8 the band names the page that plays, with its length and its start",
                   said);

            Tableau quiet;
            check (upic::tableau::pieceReading (quiet, -1) == "The piece: no pages timed."
                       && upic::tableau::pieceReading (quiet, 3) == "The piece: no pages timed.",
                   "U8 a band with nothing timed says so instead of guessing",
                   upic::tableau::pieceReading (quiet, 3));

            // The view says the kernel's sentence, and its title is that sentence:
            // a plain component is read as its title alone, so the string has to
            // live there too and not only behind a handler this suite cannot reach.
            TableauStrip voice;
            voice.setDurations ({ 12.0, 8.0, 5.0 });
            voice.setPlayingPage (1);
            const bool agrees = voice.reading() == upic::tableau::pieceReading (tb, 1);
            const bool titled = voice.getTitle() == voice.reading();
            voice.setPlayingPage (0);
            check (agrees && titled && voice.getTitle() == voice.reading()
                       && voice.reading().contains ("page 1 playing"),
                   "U8 the band's title is its sentence and follows the transport",
                   voice.reading());

            // The join is a different sentence from the title: one page, said once, at the moment the
            // transport crosses into it. What no check can reach is whether it says too much - that
            // is a hand on the keys with Narrator on - so these pin the words, the edge they fire on,
            // and the one thing about sound this suite can prove: a strip with no window makes no call.
            const auto spokenPage = upic::tableau::pageAnnouncement (tb, 1);
            check (spokenPage.contains ("Page 2 of 3") && spokenPage.contains ("8.0 seconds")
                       && spokenPage.contains ("from 12.0"),
                   "U8 the band says the page it crossed into, with its place and its own two numbers",
                   spokenPage);

            Tableau nothing;
            check (upic::tableau::pageAnnouncement (nothing, 0).isEmpty ()
                       && upic::tableau::pageAnnouncement (tb, -1).isEmpty ()
                       && upic::tableau::pageAnnouncement (tb, 3).isEmpty (),
                   "U8 the band keeps quiet about a page that is not there",
                   upic::tableau::pageAnnouncement (tb, 3) + " / "
                       + upic::tableau::pageAnnouncement (nothing, 0));

            TableauStrip talker;
            talker.setDurations ({ 12.0, 8.0, 5.0 });
            talker.setPlayingPage (0);
            const int once = talker.getAnnouncements ();
            talker.setPlayingPage (0);            // the same page, as a tick hands it
            const int repeated = talker.getAnnouncements ();
            talker.setPlayingPage (2);
            check (once == 1 && repeated == 1 && talker.getAnnouncements () == 2
                       && talker.lastAnnouncement().contains ("Page 3 of 3"),
                   "U8 a join is spoken once and a tick repeats nothing",
                   juce::String (once) + ", " + juce::String (repeated) + ", "
                       + juce::String (talker.getAnnouncements ()) + ": "
                       + talker.lastAnnouncement());

            talker.setPlayingPage (-1);           // the workspace closed
            check (talker.getAnnouncements () == 2 && talker.announcement().isEmpty (),
                   "U8 the band has nothing to say when the transport leaves the piece",
                   juce::String (talker.getAnnouncements ()) + " said, now \""
                       + talker.announcement() + "\"");

            // One numbering, so the page named in the announcement is the page named in
            // the piece's sentence, which is how the canvas counts it in its caption too.
            check (talker.lastAnnouncement().contains ("Page 3")
                       && upic::tableau::pieceReading (tb, 2).contains ("page 3 playing"),
                   "U8 the announced page and the spoken piece name the same page",
                   talker.lastAnnouncement() + " / " + upic::tableau::pieceReading (tb, 2));

            // The guard that keeps an automated run from talking to the room is the window, not the
            // listener: this machine reports SPI_GETSCREENREADER true, so a call made from a bare
            // component would be spoken, and JUCE will not hand out a handler without a window either
            // (juce_Component.cpp:3325). The strip still decides what it would say.
            check (talker.getAnnouncements () == 2 && talker.getVoiced () == 0
                       && talker.getWindowHandle() == nullptr,
                   "U8 a band with no window chooses its sentence and keeps silent",
                   juce::String (talker.getAnnouncements ()) + " chosen, "
                       + juce::String (talker.getVoiced ()) + " voiced, handle "
                       + (talker.getWindowHandle() == nullptr ? "none" : "present"));

            // The voice is the owner's to take back, and taking it back is not declining the band:
            // the words, the title and the page it holds stay exactly where they were and only the
            // call is withheld. The count of refusals exists because a headless strip voices nothing
            // either way, so without it "I ordered this quiet" and "there was no window" would look
            // identical to the suite - and to anyone reading this file a year from now.
            TableauStrip hush;
            hush.setDurations ({ 12.0, 8.0, 5.0 });
            check (hush.getAnnouncementsEnabled () && hush.getMuted () == 0,
                   "U8 a band is born speaking",
                   juce::String (hush.getAnnouncementsEnabled () ? "on" : "off") + ", "
                       + juce::String (hush.getMuted ()) + " refused");

            hush.setAnnouncementsEnabled (false);
            hush.setPlayingPage (0);
            hush.setPlayingPage (1);
            check (hush.getAnnouncements () == 2 && hush.getMuted () == 2 && hush.getVoiced () == 0
                       && hush.lastAnnouncement().contains ("Page 2 of 3"),
                   "U8 a muted band counts the joins it refused and still knows which one it crossed",
                   juce::String (hush.getAnnouncements ()) + " chosen, "
                       + juce::String (hush.getMuted ()) + " refused, last: "
                       + hush.lastAnnouncement());

            check (hush.getTitle() == hush.reading() && hush.getPlayingPage() == 1
                       && hush.reading().contains ("page 2 playing"),
                   "U8 a band with its voice off still reads the piece out to anyone who asks",
                   hush.getTitle());

            hush.setAnnouncementsEnabled (true);
            hush.setPlayingPage (2);
            check (hush.getAnnouncements () == 3 && hush.getMuted () == 2,
                   "U8 the voice returns on the next join and the refusals stay owed",
                   juce::String (hush.getAnnouncements ()) + " chosen, "
                       + juce::String (hush.getMuted ()) + " refused");
        }

        // The band drives its own repaints off the transport, so it has to stop
        // when it has no room: the workspace collapses to an empty rect when it
        // is closed, and a message-thread wake-up is a cost the app pays. A bare
        // component is born invisible, and the strips above were sized in order
        // to be painted, so this asks about its own.
        TableauStrip roomless;
        roomless.setVisible (true);
        const bool roomlessAsked = roomless.isTimerRunning ();
        roomless.setSize (300, TableauStrip::kIdealHeight);
        const bool sizedAsked = roomless.isTimerRunning ();
        roomless.setSize (0, 0);
        const bool shrunkAsked = roomless.isTimerRunning ();
        check (! roomlessAsked && sizedAsked && ! shrunkAsked,
               "U8 a band asks for repaints only while it has a size",
               juce::String (roomlessAsked ? "asked" : "quiet") + " shown with no room, "
                   + (sizedAsked ? "asked" : "quiet") + " at 300x"
                   + juce::String (TableauStrip::kIdealHeight) + ", "
                   + (shrunkAsked ? "still asked" : "quiet") + " once shrunk");

        strip.setVisible (true);
        const bool stripAsked = strip.isTimerRunning ();
        strip.setSize (0, 0);
        check (stripAsked && ! strip.isTimerRunning (),
               "U8 a band with no room stops asking",
               juce::String (stripAsked ? "asked" : "quiet") + " painted at 300x"
                   + juce::String (TableauStrip::kIdealHeight) + ", "
                   + (strip.isTimerRunning () ? "still asking" : "quiet") + " at "
                   + juce::String (strip.getWidth ()) + "x" + juce::String (strip.getHeight ()));

        // ---- the room it takes
        PageWorkspace ws;
        ws.setSize (800, 400);
        const std::vector<ScoreEditor*> two (2, nullptr);
        ws.setCanvases (two);
        ws.setPieceDurations ({ 5.0, 5.0 });
        const auto firstCanvas = ws.boundsForCanvas (0);
        check (firstCanvas.getY () == TableauStrip::kIdealHeight
                   && ws.getOverview().getWidth () == 800
                   && ws.getOverview().getHeight () == TableauStrip::kIdealHeight,
               "U8 the band takes its room from above the canvases, not out of them",
               "canvas top at " + juce::String (firstCanvas.getY ()) + " px, band "
                   + juce::String (ws.getOverview().getWidth ()) + "x"
                   + juce::String (ws.getOverview().getHeight ()));

        ws.setPieceDurations ({});
        check (ws.boundsForCanvas (0).getY () == 0,
               "U8 a workspace with no piece gives the room back",
               "canvas top at " + juce::String (ws.boundsForCanvas (0).getY ()) + " px");

        // The band is the one readout that costs a row of canvas, so the choice to
        // give it up belongs to the workspace - and it is a choice about the room,
        // not about the piece: the durations stay with the band, so taking it back
        // needs no rebind from the app.
        ws.setPieceDurations ({ 12.0, 8.0, 5.0 });
        const auto withBand = ws.boundsForCanvas (0);
        ws.setBandShown (false);
        const auto withoutBand = ws.boundsForCanvas (0);
        check (withBand.getY () == TableauStrip::kIdealHeight
                   && withoutBand.getY () == 0 && ! ws.getOverview().isVisible ()
                   && withoutBand.getHeight () == withBand.getHeight () + TableauStrip::kIdealHeight,
               "U8 a declined band hands its thirty-four units back to the canvases",
               "canvas " + withBand.toString () + " -> " + withoutBand.toString ());

        const auto kept = ws.getOverview().reading ();
        check (kept.contains ("25.0 seconds in all") && ws.getOverview().pageCount () == 3,
               "U8 a declined band still knows the piece it was showing", kept);

        ws.setBandShown (true);
        check (ws.getOverview().isVisible () && ws.boundsForCanvas (0) == withBand,
               "U8 taking the decline back restores the band and the split exactly",
               ws.boundsForCanvas (0).toString ());
    }
}
