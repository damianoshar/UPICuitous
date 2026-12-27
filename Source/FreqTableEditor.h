#pragma once
#include <JuceHeader.h>
#include "LibraryManager.h"
#include "UpicModel.h"
#include "OverlayCard.h"
#include "CardTheme.h"
#include "CanvasTheme.h"
#include "CurvePlot.h"
#include "ControlTheme.h"
#include "PlotTheme.h"
#include "TextTheme.h"
#include "TypeTheme.h"   // R5.26: the app's typography, at an edge of its own
#include "UiMetrics.h"
#include "SurfaceTheme.h"     // P10: the surface roles' whole styles
#include "UpicButtonIcons.h"  // P10: the named surface roles

//==============================================================================
// WP1: the drawn frequency-table editor (the New UPIC's editable conversion
// tables). The editor is an in-app overlay for the same reason the audio and
// MIDI settings are: Android has no closable dialog windows.
//
// It edits ONE of the page's four spaces. The page's vertical axis is the
// x axis (left = bottom of the drawing, right = top), and the frequency the
// position sounds at is the y axis, on a log scale across the page's ambitus.
//
// Editing is committed on mouse-up (never during the drag), so the model is
// only touched once per gesture - the host wraps that commit in an undo
// transaction and republishes the snapshot. The audio thread keeps rendering
// the old table until the commit, which is exactly the behaviour a drawn
// curve wants.
//==============================================================================
class FreqTableEditor : public juce::Component
{
    // The suites drive the editor through this friend; its definition lives
    // with the tests (Source/SelfTests/SelfTestAccess.h).
    friend struct SelfTestAccess;

public:
    // The host applies these to the model (under the model lock) and wraps
    // the call in its undo transaction.
    std::function<void (const std::vector<upic::TablePoint>&)> onCommitCurve;
    std::function<void (bool inverted, bool stepped, int divisions)> onCommitFlags;
    std::function<void()> onReset;
    std::function<void()> onClose;

    // WP7: a frequency table is destination-bound (one page space), but it
    // can still be published to and imported from the user library. The
    // manager supplies the source switch and the library rows only.
    LibraryManager library { "freq" };

    FreqTableEditor()
    {
        setName ("freqTableEd");
        // P10: this shell is a card.
        upic::buttonIcons::declareSurfaceRole (*this,
            upic::ui_metrics::surface_roles::card);
        setWantsKeyboardFocus (true);

        for (auto* b : { &lineBtn, &drawBtn, &invertBtn, &stepBtn, &resetBtn, &closeBtn })
        {
            b->setColour (juce::TextButton::buttonColourId,
                          juce::Colour (upic::control_theme::look().buttonFace));
            b->setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff4a6a9a));
            addAndMakeVisible (b);
        }
        lineBtn.setName ("ftLineBtn");   drawBtn.setName ("ftDrawBtn");
        invertBtn.setName ("ftInvertBtn"); stepBtn.setName ("ftStepBtn");
        resetBtn.setName ("ftResetBtn"); closeBtn.setName ("ftCloseBtn");

        lineBtn.setClickingTogglesState (true);
        lineBtn.setToggleState (true, juce::dontSendNotification);
        lineBtn.setTooltip ("Drag a straight line from the bottom to the top of the page");
        drawBtn.setClickingTogglesState (true);
        drawBtn.setTooltip ("Draw the curve freehand (one stroke replaces the table)");
        invertBtn.setClickingTogglesState (true);
        invertBtn.setTooltip ("Mirror the drawn table top to bottom");
        stepBtn.setClickingTogglesState (true);
        stepBtn.setTooltip ("Quantise the table to equal divisions per octave");
        resetBtn.setTooltip ("Back to the page's plain mapping (the preset)");
        closeBtn.setTooltip ("Close the table editor");

        lineBtn.onClick = [this] { drawBtn.setToggleState (! lineBtn.getToggleState(),
                                                          juce::dontSendNotification); };
        drawBtn.onClick = [this] { lineBtn.setToggleState (! drawBtn.getToggleState(),
                                                          juce::dontSendNotification); };
        invertBtn.onClick = [this] { commitFlags(); };
        stepBtn.onClick   = [this] { commitFlags(); };
        cutBox.onChange   = [this] { commitFlags(); };
        resetBtn.onClick  = [this] { if (onReset) onReset(); };
        closeBtn.onClick  = [this] { close(); };

        cutBox.setName ("ftCutBox");
        cutBox.setTooltip ("The table's staircase: equal divisions per octave");
        addAndMakeVisible (cutBox);
        int common[] = { 1, 2, 3, 4, 6, 7, 8, 12, 16, 19, 24, 31, 48, 53, 72, 96 };
        for (int d : common) cutBox.addItem (juce::String (d) + " / oct", d);
        cutBox.setSelectedId (12, juce::dontSendNotification);

        // WP7: the panel has no separate piece-bank commands, so the shared
        // manager supplies only the Piece/User bridge and its library rows.
        addAndMakeVisible (library);
        library.setPieceCommandsVisible (false);
        library.setSelector (libraryBox);
        // U11: the bank list has no caption of its own inside the manager.
        libraryBox.setTooltip ("Freq table in this piece\nthe frequency table to load");

        setVisible (false);
    }

    //--------------------------------------------------------------------------
    void open (const upic::FreqSpaceDef& def, double ambLo, double ambHi,
               const juce::String& titleText)
    {
        shownDef = def;
        ambLoHz = juce::jmax (1.0e-3, ambLo);
        ambHiHz = juce::jmax (ambLoHz * 1.001, ambHi);
        title = titleText;
        dragging = false;
        dragPts.clear();
        invertBtn.setToggleState (shownDef.inverted, juce::dontSendNotification);
        stepBtn.setToggleState (shownDef.stepped, juce::dontSendNotification);
        cutBox.setSelectedId (juce::jlimit (1, 99, shownDef.stepDivisions > 0
                                                     ? shownDef.stepDivisions : 12),
                              juce::dontSendNotification);
        setVisible (true);
        toFront (true);
        grabKeyboardFocus();
        repaint();
    }

    bool isOpen() const { return isVisible(); }

    void close()
    {
        dragging = false;
        dragPts.clear();
        setVisible (false);
        if (onClose) onClose();
    }

    //--------------------------------------------------------------------------
    juce::Rectangle<int> cardRect() const
    {
        // R5.11: the card's rectangle is the overlay shell's rule.
        const auto r = upic::overlay_card::cardFor (upic::overlay_card::Shell::FreqTable,
                                                    getWidth(), getHeight());
        return juce::Rectangle<int> (r.x, r.y, r.w, r.h);
    }

    juce::Rectangle<float> plotRect() const
    {
        auto card = cardRect().reduced (upic::overlay_card::kPaddingX, upic::overlay_card::kPaddingY);
        card.removeFromTop (titleH);
        card.removeFromTop (libraryH);
        card.removeFromBottom (actionBarHeight());
        return card.toFloat();
    }

    void paint (juce::Graphics& g) override
    {
        // R5.12: the card's frame is the theme's frame.
        // P10: the card's surface and title step are its role's style.
        const auto& cardStyle = upic::surface_theme::styleFor (
            upic::ui_metrics::surface_roles::card);
        g.fillAll (juce::Colour (upic::card_theme::look().backdrop));
        auto card = cardRect();
        g.setColour (juce::Colour (cardStyle.colour));
        g.fillRoundedRectangle (card.toFloat(), upic::card_theme::look().radius);
        g.setColour (juce::Colour (upic::card_theme::look().border));
        g.drawRoundedRectangle (card.toFloat().reduced (upic::card_theme::look().borderInset),
                                upic::card_theme::look().radius, upic::card_theme::look().borderWidth);

        g.setFont (upic::type_theme::font (cardStyle.type));
        g.setColour (juce::Colour (upic::card_theme::look().title));
        g.drawText (title, card.reduced (18, 0).removeFromTop (titleH),
                    juce::Justification::centredLeft);

        const auto plot = plotRect();
        g.setColour (juce::Colour (upic::canvas_theme::look().overlay.fill));
        g.fillRect (plot);

        // octave grid + labels (the lines are frequencies, so they are the
        // real pitch landmarks the drawing is mapped to)
        const double loLog = std::log2 (ambLoHz), hiLog = std::log2 (ambHiHz);
        g.setFont (upic::type_theme::font (upic::type_theme::look().caption));
        for (int oct = (int) std::ceil (loLog); oct <= (int) std::floor (hiLog); ++oct)
        {
            const float yy = yForLog2 ((double) oct);
            g.setColour (juce::Colour (upic::plot_theme::look().gridLine));
            g.drawHorizontalLine ((int) yy, plot.getX(), plot.getRight());
            g.setColour (juce::Colour (upic::text_theme::look().muted));
            g.drawText (juce::String (std::lround (std::exp2 ((double) oct))) + " Hz",
                        juce::Rectangle<float> (plot.getX() + 4.0f, yy - 11.0f, 70.0f, 10.0f),
                        juce::Justification::centredLeft);
        }
        g.setColour (juce::Colour (upic::plot_theme::look().gridLine));
        for (int q = 0; q <= 4; ++q)
        {
            const float xx = xForNorm ((float) q / 4.0f);
            g.drawVerticalLine ((int) xx, plot.getY(), plot.getBottom());
        }

        // the space's frequency range, so the user sees where the table lands
        double sLo = 0.0, sHi = 0.0;
        upic::freqSpaceRange (ambLoHz, ambHiHz, juce::jlimit (0, 6, shownDef.preset), sLo, sHi);
        g.setColour (juce::Colour (upic::canvas_theme::look().overlay.border));
        g.drawRect (plot, upic::canvas_theme::look().borderWidth);
        g.setFont (upic::type_theme::font (upic::type_theme::look().caption));
        g.setColour (juce::Colour (upic::plot_theme::look().captionRange));
        g.drawText (juce::String (sLo, 1) + " - " + juce::String (sHi, 1) + " Hz",
                    juce::Rectangle<float> (plot.getRight() - 130.0f, plot.getBottom() + 2.0f,
                                            126.0f, 12.0f),
                    juce::Justification::centredRight);

        // the curve (the drag preview wins while a gesture is in flight)
        const std::vector<upic::TablePoint>& pts = dragging ? dragPts : shownDef.points;
        juce::Path path;
        const bool usePts = pts.size() >= 2;
        if (usePts)
        {
            path.startNewSubPath (xForNorm (pts.front().x), yForLog2 (pts.front().log2Hz));
            for (size_t i = 1; i < pts.size(); ++i)
                path.lineTo (xForNorm (pts[i].x), yForLog2 (pts[i].log2Hz));
        }
        else
        {
            // no drawn table yet: show the preset's straight line as a ghost
            path.startNewSubPath (xForNorm (0.0f), yForLog2 (std::log2 (sLo)));
            path.lineTo (xForNorm (1.0f), yForLog2 (std::log2 (sHi)));
        }
        g.setColour (usePts || dragging ? juce::Colour (upic::plot_theme::look().curve)
                                        : juce::Colour (upic::plot_theme::look().curveFaint));
        g.strokePath (path, juce::PathStrokeType (2.0f));

        if (shownDef.inverted || invertBtn.getToggleState())
        {
            g.setColour (juce::Colour (upic::plot_theme::look().captionWarning));
            g.setFont (upic::type_theme::font (upic::type_theme::look().caption));
            g.drawText ("inverted", plot.reduced (6.0f).removeFromBottom (14.0f),
                        juce::Justification::centredRight);
        }

        g.setColour (juce::Colour (upic::text_theme::look().muted));
        g.setFont (upic::type_theme::font (upic::type_theme::look().caption));
        g.drawText ("drawing position  (bottom -> top of the page)",
                    juce::Rectangle<float> (plot.getX(), plot.getBottom() + 2.0f,
                                            plot.getWidth() * 0.5f, 12.0f),
                    juce::Justification::centredLeft);
    }

    void resized() override
    {
        auto card = cardRect().reduced (upic::overlay_card::kPaddingX, upic::overlay_card::kPaddingY);
        card.removeFromTop (titleH);
        library.setBounds (card.removeFromTop (libraryH).reduced (0, 2));

        auto bar = card.removeFromBottom (actionBarHeight());
        if (! actionBarWraps())
        {
            auto row = bar.reduced (0, 4);
            const int h = row.getHeight();
            lineBtn.setBounds (row.removeFromLeft (58).withHeight (h));
            row.removeFromLeft (upic::ui_metrics::inlineGap);
            drawBtn.setBounds (row.removeFromLeft (58).withHeight (h));
            row.removeFromLeft (upic::ui_metrics::groupGap);
            invertBtn.setBounds (row.removeFromLeft (66).withHeight (h));
            row.removeFromLeft (upic::ui_metrics::inlineGap);
            stepBtn.setBounds (row.removeFromLeft (54).withHeight (h));
            row.removeFromLeft (upic::ui_metrics::inlineGap);
            cutBox.setBounds (row.removeFromLeft (78).withHeight (h));
            closeBtn.setBounds (row.removeFromRight (upic::ui_metrics::closeButton).withHeight (h));
            row.removeFromRight (upic::ui_metrics::sectionGap);
            resetBtn.setBounds (row.removeFromRight (upic::ui_metrics::closeButton).withHeight (h));
            return;
        }

        // P4: below the measured row width the action bar wraps instead of
        // clamping the last buttons to zero.
        auto row1 = bar.removeFromTop (buttonH).reduced (0, 4);
        const int h1 = row1.getHeight();
        lineBtn.setBounds (row1.removeFromLeft (58).withHeight (h1));
        row1.removeFromLeft (upic::ui_metrics::inlineGap);
        drawBtn.setBounds (row1.removeFromLeft (58).withHeight (h1));
        row1.removeFromLeft (upic::ui_metrics::groupGap);
        invertBtn.setBounds (row1.removeFromLeft (66).withHeight (h1));
        row1.removeFromLeft (upic::ui_metrics::inlineGap);
        stepBtn.setBounds (row1.removeFromLeft (54).withHeight (h1));
        row1.removeFromLeft (upic::ui_metrics::inlineGap);
        cutBox.setBounds (row1.removeFromLeft (78).withHeight (h1));

        bar.removeFromTop (upic::ui_metrics::rowGap);
        auto row2 = bar.removeFromTop (buttonH).reduced (0, 4);
        const int h2 = row2.getHeight();
        closeBtn.setBounds (row2.removeFromRight (upic::ui_metrics::closeButton).withHeight (h2));
        row2.removeFromRight (upic::ui_metrics::sectionGap);
        resetBtn.setBounds (row2.removeFromRight (upic::ui_metrics::closeButton).withHeight (h2));
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (! cardRect().contains (e.getPosition()))
        {
            if (onClose) close();
            return;
        }
        if (! plotRect().contains (e.position)) return;

        dragging = true;
        dragPts.clear();
        if (lineBtn.getToggleState())
            anchor = e.position;
        dragPts.push_back (pointAt (e.position));
        repaint();
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (! dragging) return;
        const auto p = e.position;
        if (lineBtn.getToggleState())
        {
            dragPts.clear();
            dragPts.push_back (pointAt (anchor));
            dragPts.push_back (pointAt (p));
        }
        else
        {
            const auto pt = pointAt (p);
            // one point per ~3 px, so a freehand stroke stays a compact table
            if (dragPts.empty()
                || upic::curve_plot::shouldAppend (curvePlot(), dragPts.back().x, pt.x))
                dragPts.push_back (pt);
        }
        repaint();
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        if (! dragging) return;
        dragging = false;
        // a click without a drag (or a degenerate line) leaves the table alone
        if (dragPts.size() >= 2 && std::abs (dragPts.back().x - dragPts.front().x) > 1.0e-4f)
        {
            if (onCommitCurve) onCommitCurve (dragPts);
            shownDef.points = dragPts;
            shownDef.editable = true;
        }
        dragPts.clear();
        repaint();
    }

    bool keyPressed (const juce::KeyPress& k) override
    {
        if (k.getKeyCode() == juce::KeyPress::escapeKey)
        {
            close();
            return true;
        }
        return false;
    }

private:
    static constexpr int titleH = upic::ui_metrics::panelTitle;
    static constexpr int libraryH = upic::ui_metrics::listButton;
    static constexpr int buttonH = upic::ui_metrics::actionRow;

    // The one-row action bar's measured width; below it the bar wraps.
    // 58 + 4 + 58 + 12 + 66 + 4 + 54 + 4 + 78 = 338, and Close, its 8 dp gap
    // and Reset add 136.
    static constexpr int actionOneRowWidth = 478;

    bool actionBarWraps() const
    {
        const auto card = cardRect().reduced (upic::overlay_card::kPaddingX,
                                              upic::overlay_card::kPaddingY);
        return card.getWidth() < actionOneRowWidth;
    }

    int actionBarHeight() const
    {
        return actionBarWraps() ? 2 * buttonH + upic::ui_metrics::rowGap : buttonH;
    }

    upic::curve_plot::Plot curvePlot() const
    {
        const auto r = plotRect();
        return { r.getX(), r.getY(), r.getWidth(), r.getHeight() };
    }

    upic::TablePoint pointAt (juce::Point<float> p) const
    {
        const auto plot = curvePlot();
        const float nx = upic::curve_plot::normX (plot, p.x);
        const float ny = upic::curve_plot::normYTop (plot, p.y);
        const double loLog = std::log2 (ambLoHz), hiLog = std::log2 (ambHiHz);
        upic::TablePoint tp;
        tp.x = nx;
        tp.log2Hz = (float) (hiLog - (double) ny * (hiLog - loLog));
        return tp;
    }

    float xForNorm (float n) const
    {
        return upic::curve_plot::xFor (curvePlot(), n);
    }

    float yForLog2 (double l) const
    {
        const auto plot = plotRect();
        const double loLog = std::log2 (ambLoHz), hiLog = std::log2 (ambHiHz);
        const double n = juce::jlimit (0.0, 1.0, (hiLog - l) / juce::jmax (1.0e-6, hiLog - loLog));
        return plot.getY() + (float) n * plot.getHeight();
    }

    void commitFlags()
    {
        shownDef.inverted = invertBtn.getToggleState();
        shownDef.stepped  = stepBtn.getToggleState();
        shownDef.stepDivisions = stepBtn.getToggleState()
                                     ? juce::jlimit (1, 99, cutBox.getSelectedId())
                                     : 0;
        if (onCommitFlags)
            onCommitFlags (shownDef.inverted, shownDef.stepped, shownDef.stepDivisions);
        repaint();
    }

    juce::String title { "Frequency table" };
    upic::FreqSpaceDef shownDef;
    double ambLoHz = 20.0, ambHiHz = 12000.0;
    std::vector<upic::TablePoint> dragPts;
    juce::Point<float> anchor;
    bool dragging = false;

    juce::TextButton lineBtn { "Line" }, drawBtn { "Draw" },
                     invertBtn { "Invert" }, stepBtn { "Step" },
                     resetBtn { "Reset" }, closeBtn { "Close" };
    juce::ComboBox cutBox;
    juce::ComboBox libraryBox;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (FreqTableEditor)
};
