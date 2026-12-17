#pragma once
#include <JuceHeader.h>
#include "LibraryManager.h"
#include "UpicModel.h"
#include "SequenceTransport.h"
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
// WP4: the performance-sequence panel.
//
// A sequence is the performer's movement through the score: performance time
// across, page lanes down, the page-local position inside each lane. The
// panel shows that trajectory (forward, hold and reverse are all visible),
// lets a point be dragged, and offers the two edits the recorder cannot do:
// Trim (drop everything after the selected point) and Replace (re-record from
// the selected point, keeping everything before it).
//
// The transport switches are the recorder's: they call back into the main
// component, which owns the clock and the undo transaction.
//==============================================================================
class SequencePanel : public juce::Component
{
    // The suites drive the panel through this friend; its definition lives
    // with the tests (Source/SelfTests/SelfTestAccess.h).
    friend struct SelfTestAccess;

public:
    std::function<void()> onRecordToggle, onPlayToggle, onClear, onLoopToggle, onClose;
    std::function<void (const std::vector<upic::PerformancePoint>&)> onPointsEdited;
    std::function<void()> onTrim, onReplace;

    // WP7: the panel's own sequence controls stay here. The shared manager
    // supplies only the Piece/User bridge and the library rows.
    LibraryManager library { "seq" };

    SequencePanel()
    {
        setName ("sequencePanel");
        // P10: this shell is a card.
        upic::buttonIcons::declareSurfaceRole (*this,
            upic::ui_metrics::surface_roles::card);
        setWantsKeyboardFocus (true);

        for (auto* b : { &recBtn, &playBtn, &clearBtn, &loopBtn,
                         &trimBtn, &replaceBtn, &closeBtn })
        {
            b->setColour (juce::TextButton::buttonColourId,
                          juce::Colour (upic::control_theme::look().buttonFace));
            b->setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xffa04a4a));
            addAndMakeVisible (b);
        }
        recBtn.setName ("sqRecBtn");        playBtn.setName ("sqPlayBtn");
        clearBtn.setName ("sqClearBtn");    loopBtn.setName ("sqLoopBtn");
        trimBtn.setName ("sqTrimBtn");      replaceBtn.setName ("sqReplaceBtn");
        closeBtn.setName ("sqCloseBtn");

        recBtn.setClickingTogglesState (true);
        loopBtn.setClickingTogglesState (true);
        // The transport's wording is the sequence transport's own (R5.8):
        // the card, the panel and the view say the same thing, so the three
        // cannot drift apart again.
        namespace st = upic::sequence_transport;
        recBtn.setTooltip (st::tooltip (st::Control::Record));
        playBtn.setTooltip (st::tooltip (st::Control::Play));
        clearBtn.setTooltip ("Erase the recorded points");
        loopBtn.setTooltip (st::tooltip (st::Control::Loop));
        trimBtn.setTooltip ("Drop the points after the selected one");
        replaceBtn.setTooltip ("Re-record from the selected point, keeping what came before");
        closeBtn.setTooltip ("Close the sequence panel");

        recBtn.onClick = [this] { if (onRecordToggle) onRecordToggle(); };
        playBtn.onClick = [this] { if (onPlayToggle) onPlayToggle(); };
        clearBtn.onClick = [this] { if (onClear) onClear(); };
        loopBtn.onClick = [this] { if (onLoopToggle) onLoopToggle(); };
        trimBtn.onClick = [this] { if (onTrim) onTrim(); };
        replaceBtn.onClick = [this] { if (onReplace) onReplace(); };
        closeBtn.onClick = [this] { close(); };

        // WP7: the source switch, the user-library selector and the
        // Publish/Import/Folder commands live in the shared manager. The
        // panel keeps its own recorder and editing commands.
        addAndMakeVisible (library);
        library.setPieceCommandsVisible (false);
        library.setSelector (libraryBox);

        setVisible (false);
    }

    void setSequences (const std::vector<upic::PerformanceSequence>& bank,
                       const std::vector<double>& pageDurations,
                       int index, bool recording, bool playing)
    {
        seqs = bank;
        durations = pageDurations;
        sel = seqs.empty() ? -1 : juce::jlimit (0, (int) seqs.size() - 1, index);
        if (sel != lastSel) selectedPoint = -1;
        lastSel = sel;
        recBtn.setToggleState (recording, juce::dontSendNotification);
        recBtn.setButtonText (upic::sequence_transport::recordButtonText (recording));
        playBtn.setButtonText (upic::sequence_transport::playButtonText (playing));
        loopBtn.setToggleState (sel >= 0 && seqs[(size_t) sel].loop,
                                juce::dontSendNotification);
        const bool on = sel >= 0 && ! recording;
        clearBtn.setEnabled (on);
        trimBtn.setEnabled (on && selectedPoint >= 0);
        replaceBtn.setEnabled (on && selectedPoint >= 0);
        repaint();
    }

    bool isOpen() const { return isVisible(); }
    void close()
    {
        setVisible (false);
        if (onClose) onClose();
    }

    juce::Rectangle<int> cardRect() const
    {
        // R5.11: the card's rectangle is the overlay shell's rule.
        const auto r = upic::overlay_card::cardFor (upic::overlay_card::Shell::Sequence,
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

    int pageCount() const
    {
        int pages = juce::jmax (1, (int) durations.size());
        if (sel >= 0 && sel < (int) seqs.size())
            for (auto& p : seqs[(size_t) sel].points)
                pages = juce::jmax (pages, p.page + 1);
        return pages;
    }

    //--------------------------------------------------------------------------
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

        const auto* s = (sel >= 0 && sel < (int) seqs.size()) ? &seqs[(size_t) sel] : nullptr;
        g.setFont (upic::type_theme::font (cardStyle.type));
        g.setColour (juce::Colour (upic::card_theme::look().title));
        g.drawText (s != nullptr ? "Performance sequence - " + s->name
                                 : juce::String ("Performance sequence"),
                    card.reduced (18, 0).removeFromTop (titleH),
                    juce::Justification::centredLeft);

        const auto plot = plotRect();
        g.setColour (juce::Colour (upic::canvas_theme::look().overlay.fill));
        g.fillRect (plot);
        g.setColour (juce::Colour (upic::canvas_theme::look().overlay.border));
        g.drawRect (plot, upic::canvas_theme::look().borderWidth);

        const int pages = pageCount();
        const float laneH = plot.getHeight() / (float) pages;

        // page lanes: page 0 is the bottom lane
        g.setFont (upic::type_theme::font (upic::type_theme::look().caption));
        for (int p = 0; p < pages; ++p)
        {
            const float y = plot.getBottom() - (float) p * laneH;
            g.setColour (juce::Colour (upic::plot_theme::look().gridLine));
            g.drawHorizontalLine ((int) y, plot.getX(), plot.getRight());
            g.setColour (juce::Colour (upic::text_theme::look().muted));
            g.drawText ("page " + juce::String (p + 1),
                        juce::Rectangle<float> (plot.getX() + 4.0f, y - 11.0f, 70.0f, 10.0f),
                        juce::Justification::centredLeft);
        }

        if (s != nullptr && s->points.size() >= 2)
        {
            const double len = juce::jmax (1.0e-6, s->lengthSec());
            const auto& line = dragging ? dragPoints : s->points;
            juce::Path path;
            bool started = false;
            for (auto& p : line)
            {
                const float x = xFor (p, len);
                const float y = yFor (p, pages);
                if (! started) { path.startNewSubPath (x, y); started = true; }
                else path.lineTo (x, y);
            }
            g.setColour (juce::Colour (upic::plot_theme::look().curve));
            g.strokePath (path, juce::PathStrokeType (1.8f));

            // the selected point, for Trim / Replace
            if (selectedPoint >= 0 && selectedPoint < (int) line.size())
            {
                const auto& p = line[(size_t) selectedPoint];
                g.setColour (juce::Colour (upic::plot_theme::look().playhead));
                g.fillEllipse (xFor (p, len) - 4.0f, yFor (p, pages) - 4.0f, 8.0f, 8.0f);
            }
        }

        g.setColour (juce::Colour (upic::text_theme::look().muted));
        g.setFont (upic::type_theme::font (upic::type_theme::look().caption));
        const juce::String info = s != nullptr
            ? juce::String ((int) s->points.size()) + " points  /  "
              + juce::String (s->lengthSec(), 2) + " s"
              + (s->loop ? "  /  loop" : juce::String())
              + (selectedPoint >= 0 ? "  /  point " + juce::String (selectedPoint + 1) : juce::String())
            : juce::String ("No sequence yet - press Record while you play or scrub");
        g.drawText (info, juce::Rectangle<float> (plot.getX(), plot.getBottom() + 2.0f,
                                                  plot.getWidth(), 12.0f),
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
            recBtn.setBounds (row.removeFromLeft (66));
            row.removeFromLeft (upic::ui_metrics::rowGap);
            playBtn.setBounds (row.removeFromLeft (60));
            row.removeFromLeft (upic::ui_metrics::rowGap);
            loopBtn.setBounds (row.removeFromLeft (56));
            row.removeFromLeft (upic::ui_metrics::groupGap);
            trimBtn.setBounds (row.removeFromLeft (56));
            row.removeFromLeft (upic::ui_metrics::rowGap);
            replaceBtn.setBounds (row.removeFromLeft (74));
            row.removeFromLeft (upic::ui_metrics::groupGap);
            clearBtn.setBounds (row.removeFromLeft (56));
            closeBtn.setBounds (row.removeFromRight (upic::ui_metrics::closeButton));
            return;
        }

        // P4: below the measured row width the action bar wraps instead of
        // crushing the last buttons to zero.
        auto row1 = bar.removeFromTop (buttonH).reduced (0, 4);
        recBtn.setBounds (row1.removeFromLeft (66));
        row1.removeFromLeft (upic::ui_metrics::rowGap);
        playBtn.setBounds (row1.removeFromLeft (60));
        row1.removeFromLeft (upic::ui_metrics::rowGap);
        loopBtn.setBounds (row1.removeFromLeft (56));
        row1.removeFromLeft (upic::ui_metrics::groupGap);
        trimBtn.setBounds (row1.removeFromLeft (56));

        bar.removeFromTop (upic::ui_metrics::rowGap);
        auto row2 = bar.removeFromTop (buttonH).reduced (0, 4);
        replaceBtn.setBounds (row2.removeFromLeft (74));
        row2.removeFromLeft (upic::ui_metrics::rowGap);
        clearBtn.setBounds (row2.removeFromLeft (56));
        closeBtn.setBounds (row2.removeFromRight (upic::ui_metrics::closeButton));
    }

    //--------------------------------------------------------------------------
    void mouseDown (const juce::MouseEvent& e) override
    {
        if (! cardRect().contains (e.getPosition())) { close(); return; }
        const auto plot = plotRect();
        if (! plot.contains (e.position)) return;
        const int hit = hitPoint (e.position);
        if (hit < 0) { selectedPoint = -1; refreshEditButtons(); repaint(); return; }
        selectedPoint = hit;
        dragging = true;
        dragPoints = seqs[(size_t) sel].points;
        refreshEditButtons();
        repaint();
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (! dragging || sel < 0 || selectedPoint < 0 || selectedPoint >= (int) dragPoints.size())
            return;
        const auto plot = plotRect();
        const int pages = pageCount();
        const float laneH = plot.getHeight() / (float) pages;
        const double len = juce::jmax (1.0e-6, seqs[(size_t) sel].lengthSec());

        auto& p = dragPoints[(size_t) selectedPoint];
        p.t = juce::jlimit (0.0, (double) upic::limits::kMaxSequenceSeconds,
                            (double) upic::curve_plot::normX (curvePlot (plot), e.position.x) * len);
        p.page = juce::jlimit (0, pages - 1,
                               (int) ((plot.getBottom() - e.position.y) / juce::jmax (1.0f, laneH)));
        const double dur = pageDuration (p.page);
        const float laneBottom = plot.getBottom() - (float) p.page * laneH;
        const double f = juce::jlimit (0.0, 1.0,
            (double) ((laneBottom - e.position.y) / juce::jmax (1.0f, laneH)));
        p.pos = juce::jlimit (0.0, dur, f * dur);
        repaint();
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        if (! dragging) return;
        dragging = false;
        if (sel < 0) return;
        std::sort (dragPoints.begin(), dragPoints.end(),
                   [] (const upic::PerformancePoint& a, const upic::PerformancePoint& b)
                   { return a.t < b.t; });
        if (onPointsEdited) onPointsEdited (dragPoints);
    }

    bool keyPressed (const juce::KeyPress& k) override
    {
        if (k.getKeyCode() == juce::KeyPress::escapeKey) { close(); return true; }
        return false;
    }

    int selectedPointIndex() const { return selectedPoint; }

private:
    static constexpr int titleH = upic::ui_metrics::panelTitle;
    static constexpr int libraryH = upic::ui_metrics::listButton;
    static constexpr int buttonH = upic::ui_metrics::actionRow;

    // The one-row action bar's measured width; below it the bar wraps.
    // 66 + 6 + 60 + 6 + 56 + 12 + 56 + 6 + 74 + 12 + 56 = 410, and Close
    // adds its 64.
    static constexpr int actionOneRowWidth = 474;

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

    double pageDuration (int page) const
    {
        if (page >= 0 && page < (int) durations.size() && durations[(size_t) page] > 0.0)
            return durations[(size_t) page];
        return upic::sequence_transport::kDefaultPageSeconds;
    }

    static upic::curve_plot::Plot curvePlot (const juce::Rectangle<float>& r)
    {
        return { r.getX(), r.getY(), r.getWidth(), r.getHeight() };
    }

    float xFor (const upic::PerformancePoint& p, double len) const
    {
        return upic::curve_plot::xFor (curvePlot (plotRect()), (float) (p.t / len));
    }

    float yFor (const upic::PerformancePoint& p, int pages) const
    {
        const auto plot = plotRect();
        const float laneH = plot.getHeight() / (float) pages;
        const float laneBottom = plot.getBottom() - (float) p.page * laneH;
        const double f = juce::jlimit (0.0, 1.0, p.pos / pageDuration (p.page));
        return laneBottom - (float) f * laneH;
    }

    int hitPoint (juce::Point<float> at) const
    {
        if (sel < 0) return -1;
        const auto& pts = seqs[(size_t) sel].points;
        if (pts.empty()) return -1;
        const double len = juce::jmax (1.0e-6, seqs[(size_t) sel].lengthSec());
        const int pages = pageCount();
        int best = -1;
        float bestDist = 10.0f * 10.0f;
        for (int i = 0; i < (int) pts.size(); ++i)
        {
            const float dx = xFor (pts[(size_t) i], len) - at.x;
            const float dy = yFor (pts[(size_t) i], pages) - at.y;
            const float d = dx * dx + dy * dy;
            if (d < bestDist) { bestDist = d; best = i; }
        }
        return best;
    }

    void refreshEditButtons()
    {
        const bool on = sel >= 0 && selectedPoint >= 0;
        trimBtn.setEnabled (on);
        replaceBtn.setEnabled (on);
    }

    std::vector<upic::PerformanceSequence> seqs;
    std::vector<double> durations;
    int sel = -1;
    int lastSel = -1;
    int selectedPoint = -1;
    bool dragging = false;
    std::vector<upic::PerformancePoint> dragPoints;

    juce::TextButton recBtn { "Rec" }, playBtn { "Play" },
                     clearBtn { "Clear" }, loopBtn { "Loop" },
                     trimBtn { "Trim" }, replaceBtn { "Replace" },
                     closeBtn { "Close" };
    juce::ComboBox libraryBox;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SequencePanel)
};
