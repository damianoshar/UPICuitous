#include "../ExactValue.h"
#include <JuceHeader.h>
#include "SelfTest.h"
#include "../CanvasTheme.h"
#include "../AmpTableEditor.h"
#include "../ChannelPanel.h"
#include "../EnvelopeEditor.h"
#include "../FreqTableEditor.h"
#include "../PerformanceView.h"
#include "../ScoreEditor.h"
#include "../SequencePanel.h"
#include "../WaveformEditor.h"

//==============================================================================
// R5.14 (the review's R055 and R053): the canvas's look.
//
// Every plotting surface draws the same canvas: a fill and a one-pixel
// border. The overlay cards' canvases are 0xff14141a with a 0xff3a4a6a
// frame; the main window's inspector canvases are 0xff1e1e26 with a
// 0xff34343f frame.
//
// Eight surfaces wrote those values again:
//
//     g.setColour (juce::Colour (fill));
//     g.fillRect (plot);
//     g.setColour (juce::Colour (border));
//     g.drawRect (plot, 1);
//
// This suite is the look's contract. It paints each surface off-screen and
// reads a pixel of the fill - away from the grid, the curve, the lanes and
// the labels - and the plot's frame. No window, no device and no message
// loop are needed.
//
// The values are the ones the surfaces have always painted. The move adds
// the checks that the theme holds them and that each surface paints the
// theme's role.
//==============================================================================

namespace
{
    struct PlotRef
    {
        float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
    };

    PlotRef plotOf (const juce::Rectangle<float>& r)
    {
        return { r.getX(), r.getY(), r.getWidth(), r.getHeight() };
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

    bool filledWith (const juce::Image& img, juce::Point<float> p, juce::Colour c)
    {
        return channelDistance (at (img, (int) std::lround (p.x),
                                    (int) std::lround (p.y)), c) <= 2;
    }

    bool framed (const juce::Image& img, const PlotRef& p, juce::Colour c)
    {
        const int l = (int) std::lround (p.x);
        const int t = (int) std::lround (p.y);
        const int r = (int) std::lround (p.x + p.w) - 1;
        const int b = (int) std::lround (p.y + p.h) - 1;
        return channelDistance (at (img, l, t), c) == 0
            || channelDistance (at (img, r, t), c) == 0
            || channelDistance (at (img, l, b), c) == 0
            || channelDistance (at (img, r, b), c) == 0;
    }

    // A page with a wave, so the score canvas paints its plot.
    struct ScoreRig
    {
        std::vector<upic::Waveform> waves;
        upic::Page page;
        double playhead = 0.0;
        juce::CriticalSection lock;
        ScoreEditor ed;

        ScoreRig()
        {
            waves.emplace_back (7, "R5.14", juce::Colours::red);
            page.durationSec = 8.0;
            ed.setModelLock (&lock);
            ed.bind (&page, &waves, &playhead, nullptr);
            ed.setSize (800, 400);
            ed.setShowGrid (false);
        }
    };
}

void upic::runCanvasThemeChecks (upic::SelfTest& t)
{
    auto check = [&t] (bool ok, const juce::String& name, const juce::String& detail = {})
    {
        t.check (ok, name, detail);
    };

    // The look the surfaces paint today: the overlay cards' canvases and the
    // main window's inspector canvases.
    const juce::Colour overlayFill (0xff14141a);
    const juce::Colour overlayBorder (0xff3a4a6a);
    const juce::Colour inspectorFill (0xff1e1e26);
    const juce::Colour inspectorBorder (0xff34343f);

    auto checkSurface = [&] (const juce::String& name, const juce::String& role,
                             const juce::Image& img, const PlotRef& plot,
                             juce::Colour fill, juce::Colour border,
                             juce::Point<float> probe)
    {
        check (filledWith (img, probe, fill),
               "R5.14 " + name + " paints the " + role + " canvas surface",
               at (img, (int) std::lround (probe.x), (int) std::lround (probe.y))
                   .toDisplayString (true));
        check (framed (img, plot, border),
               "R5.14 " + name + " paints the " + role + " canvas border",
               juce::String (plot.w) + " x " + juce::String (plot.h));
    };

    auto checkThemed = [&] (const juce::String& name, const juce::Image& img,
                            const PlotRef& plot, const upic::canvas_theme::Look& look,
                            juce::Point<float> probe)
    {
        check (filledWith (img, probe, juce::Colour (look.fill))
               && framed (img, plot, juce::Colour (look.border)),
               "R5.14 the theme's canvas is " + name + "'s canvas",
               at (img, (int) std::lround (probe.x), (int) std::lround (probe.y))
                   .toDisplayString (true));
    };

    // --- the overlay cards' canvases ---------------------------------------
    {
        AmpTableEditor ed;
        std::vector<upic::Envelope> bank (1);
        bank[0].name = "R5.14";
        bank[0].points = { { 0.0f, 0.0f }, { 0.5f, 0.5f }, { 1.0f, 1.0f } };
        ed.setBank (bank, std::vector<int> (1, 0), 0);
        ed.setBounds (0, 0, 1280, 800);
        const auto img = render (ed);
        const auto plot = plotOf (ed.plotRect());
        checkSurface ("the amplitude tables", "overlay", img, plot,
                      overlayFill, overlayBorder,
                      { plot.x + 6.0f, plot.y + 6.0f });
        checkThemed ("the amplitude tables", img, plot,
                     upic::canvas_theme::look().overlay,
                     { plot.x + 6.0f, plot.y + 6.0f });
    }

    {
        ChannelPanel ch;
        std::vector<upic::Channel> bank (1);
        bank[0].name = "R5.14";
        bank[0].envelope = { { 0.0f, 0.0f }, { 0.5f, 0.5f }, { 1.0f, 1.0f } };
        ch.setChannels (bank, 0);
        ch.setBounds (0, 0, 1280, 800);
        const auto img = render (ch);
        const auto plot = plotOf (ch.plotRect());
        checkSurface ("the mixer", "overlay", img, plot,
                      overlayFill, overlayBorder,
                      { plot.x + 6.0f, plot.y + 6.0f });
        checkThemed ("the mixer", img, plot, upic::canvas_theme::look().overlay,
                     { plot.x + 6.0f, plot.y + 6.0f });
    }

    {
        FreqTableEditor fe;
        const double lo = 20.0, hi = 20000.0;
        upic::FreqSpaceDef def;
        def.editable = true;
        def.points = { { 0.0f, (float) std::log2 (lo) },
                       { 0.5f, (float) std::log2 (std::sqrt (lo * hi)) },
                       { 1.0f, (float) std::log2 (hi) } };
        fe.open (def, lo, hi, "R5.14");
        fe.setBounds (0, 0, 1280, 800);
        const auto img = render (fe);
        const auto plot = plotOf (fe.plotRect());
        // the top-left corner holds the top octave's label; read between the
        // first two octave lines and past the labels
        checkSurface ("the frequency table", "overlay", img, plot,
                      overlayFill, overlayBorder,
                      { plot.x + plot.w * 0.125f, plot.y + plot.h * 0.06f });
        checkThemed ("the frequency table", img, plot, upic::canvas_theme::look().overlay,
                     { plot.x + plot.w * 0.125f, plot.y + plot.h * 0.06f });
    }

    {
        SequencePanel sp;
        upic::PerformanceSequence seq;
        seq.name = "R5.14";
        seq.points = { { 0.5, 0, 0.5 }, { 1.5, 0, 1.5 }, { 2.0, 0, 2.0 } };
        sp.setSequences ({ seq }, { 2.0 }, 0, false, false);
        sp.setBounds (0, 0, 1280, 800);
        const auto img = render (sp);
        const auto plot = plotOf (sp.plotRect());
        checkSurface ("the sequence panel", "overlay", img, plot,
                      overlayFill, overlayBorder,
                      { plot.x + 6.0f, plot.y + 6.0f });
        checkThemed ("the sequence panel", img, plot, upic::canvas_theme::look().overlay,
                     { plot.x + 6.0f, plot.y + 6.0f });
    }

    {
        PerformanceView pv;
        pv.setPages ({ "R5.14" }, { 2.0 }, 0);
        pv.addTrajectoryPoint (0, 0.5, 0.0);
        pv.addTrajectoryPoint (0, 1.0, 1.0);
        pv.addTrajectoryPoint (0, 1.5, 2.0);
        pv.setBounds (0, 0, 1280, 800);
        const auto img = render (pv);
        // the view's plot: the card's padded width past the group list, less
        // the title and the footer and the eight-by-four inset (the editor
        // keeps the accessor private; this is the same rule it paints by)
        auto card = pv.cardRect().reduced (upic::overlay_card::kPaddingX,
                                           upic::overlay_card::kPaddingY);
        card.removeFromTop (26);
        card.removeFromBottom (18);
        auto right = card;
        right.removeFromLeft (juce::jmin (430, card.getWidth()));
        const auto plot = plotOf (right.reduced (8, 4).toFloat());
        checkSurface ("the performance view", "overlay", img, plot,
                      overlayFill, overlayBorder,
                      { plot.x + 6.0f, plot.y + 6.0f });
        checkThemed ("the performance view", img, plot, upic::canvas_theme::look().overlay,
                     { plot.x + 6.0f, plot.y + 6.0f });
    }

    // --- the main window's inspector canvases ------------------------------
    {
        std::vector<upic::Envelope> envs (1);
        envs[0].points = { { 0.0f, 0.0f }, { 0.5f, 0.5f }, { 1.0f, 1.0f } };
        int selected = 0;
        EnvelopeEditor ed;
        ed.bind (&envs, &selected);
        ed.setBounds (0, 0, 600, 300);
        const auto img = render (ed);
        const auto plot = plotOf (ed.getLocalBounds().toFloat().reduced (6).withTrimmedTop (26));
        checkSurface ("the envelope inspector", "inspector", img, plot,
                      inspectorFill, inspectorBorder,
                      { plot.x + 6.0f, plot.y + 6.0f });
        checkThemed ("the envelope inspector", img, plot,
                     upic::canvas_theme::look().inspector,
                     { plot.x + 6.0f, plot.y + 6.0f });
    }

    {
        WaveformEditor ed;
        ed.setBounds (0, 0, 600, 300);
        const auto img = render (ed);
        const auto plot = plotOf (ed.getLocalBounds().toFloat().reduced (6).withTrimmedTop (18));
        checkSurface ("the waveform editor", "inspector", img, plot,
                      inspectorFill, inspectorBorder,
                      { plot.x + 6.0f, plot.y + 6.0f });
        checkThemed ("the waveform editor", img, plot,
                     upic::canvas_theme::look().inspector,
                     { plot.x + 6.0f, plot.y + 6.0f });
    }

    {
        ScoreRig rig;
        const auto img = render (rig.ed);
        const PlotRef plot { 6.0f, 4.0f, 788.0f, 390.0f };
        checkSurface ("the score canvas", "inspector", img, plot,
                      inspectorFill, inspectorBorder,
                      { 400.0f, 200.0f });
        checkThemed ("the score canvas", img, plot,
                     upic::canvas_theme::look().inspector, { 400.0f, 200.0f });
    }

    // --- the two roles ------------------------------------------------------
    check (overlayFill != inspectorFill,
           "R5.14 the overlay and the inspector surfaces are different",
           overlayFill.toDisplayString (true) + " vs " + inspectorFill.toDisplayString (true));
    check (overlayBorder != inspectorBorder,
           "R5.14 the overlay and the inspector borders are different",
           overlayBorder.toDisplayString (true) + " vs " + inspectorBorder.toDisplayString (true));

    // --- the theme holds the look the surfaces have always painted ---------
    check (upic::canvas_theme::look().overlay.fill == 0xff14141au
           && upic::canvas_theme::look().overlay.border == 0xff3a4a6au
           && upic::canvas_theme::look().inspector.fill == 0xff1e1e26u
           && upic::canvas_theme::look().inspector.border == 0xff34343fu
           && upic::exactlyEqual (upic::canvas_theme::look().borderWidth, 1.0f),
           "R5.14 the theme holds the canvases' look",
           juce::String (upic::canvas_theme::look().borderWidth) + " px border");

    check (upic::canvas_theme::look().overlay.fill != upic::canvas_theme::look().inspector.fill
           && upic::canvas_theme::look().overlay.border != upic::canvas_theme::look().inspector.border,
           "R5.14 the theme keeps the two canvas roles apart");
}
