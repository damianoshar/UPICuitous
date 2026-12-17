#pragma once
#include <JuceHeader.h>
#include "UpicModel.h"
#include "OverlayCard.h"
#include "CardTheme.h"
#include "CanvasTheme.h"
#include "CurvePlot.h"
#include "ListTheme.h"
#include "ControlTheme.h"
#include "PlotTheme.h"
#include "TextTheme.h"
#include "TypeTheme.h"   // R5.26: the app's typography, at an edge of its own
#include "UiMetrics.h"
#include "SurfaceTheme.h"     // P10: the surface roles' whole styles
#include "UpicButtonIcons.h"  // P10: the named surface roles

//==============================================================================
// WP6.4: the mixer panel. The channel list (with the name, the level, the
// mute and the solo), the channel's gain curve across the page, the curve
// presets and the new / delete / close commands.
//
// It is an in-app overlay for the same reason the other editors are: Android
// has no closable dialog windows. Channel 0 is Main and is implicit, so a
// piece that never opens this panel keeps the legacy audio path.
//==============================================================================
class ChannelPanel : public juce::Component,
                    private juce::ScrollBar::Listener
{
    // The suites drive the panel through this friend; its definition lives
    // with the tests (Source/SelfTests/SelfTestAccess.h).
    friend struct SelfTestAccess;

public:
    std::function<void (int index)> onSelectIndex;
    std::function<void (int index, const juce::String&)> onRename;
    std::function<void (int index, bool muted, bool solo)> onMuteSolo;
    std::function<void (int index, float gain)> onGain;
    // A gain DRAG is one command: the gesture opens the undo transaction
    // (onGainBegin) and closes it (onGainEnd), so a drag is one undo step
    // instead of one per mouse-move tick.
    std::function<void (int index)> onGainBegin, onGainEnd;
    std::function<void (int index, const std::vector<upic::EnvPoint>&)> onCurve;
    std::function<void()> onNew, onDelete, onClose;

    ChannelPanel()
    {
        setName ("channelPanel");
        // P10: this shell is a card.
        upic::buttonIcons::declareSurfaceRole (*this,
            upic::ui_metrics::surface_roles::card);
        setWantsKeyboardFocus (true);

        for (auto* b : { &newBtn, &delBtn, &renameBtn, &closeBtn })
        {
            b->setColour (juce::TextButton::buttonColourId,
                          juce::Colour (upic::control_theme::look().buttonFace));
            addAndMakeVisible (b);
        }
        newBtn.setName ("chNewBtn");       delBtn.setName ("chDelBtn");
        renameBtn.setName ("chRenameBtn"); closeBtn.setName ("chCloseBtn");
        newBtn.setTooltip ("Add a mixer channel");
        delBtn.setTooltip ("Delete the selected channel (its arcs return to Main)");
        renameBtn.setTooltip ("Rename the selected channel");
        closeBtn.setTooltip ("Close the mixer");

        newBtn.onClick = [this] { if (onNew) onNew(); };
        delBtn.onClick = [this] { if (onDelete) onDelete(); };
        renameBtn.onClick = [this] { commitRename(); };
        closeBtn.onClick = [this] { close(); };

        nameEd.setName ("chNameEd");
        nameEd.onReturnKey = [this] { commitRename(); };
        addAndMakeVisible (nameEd);

        muteBtn.setName ("chMuteBtn"); soloBtn.setName ("chSoloBtn");
        muteBtn.setClickingTogglesState (true);
        soloBtn.setClickingTogglesState (true);
        muteBtn.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xffa04a4a));
        soloBtn.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff4a8a4a));
        muteBtn.setTooltip ("Silence the channel");
        soloBtn.setTooltip ("Play only the soloed channel(s)");
        muteBtn.onClick = [this] { commitMuteSolo(); };
        soloBtn.onClick = [this] { commitMuteSolo(); };
        addAndMakeVisible (muteBtn);
        addAndMakeVisible (soloBtn);

        gainSl.setName ("chGainSl");
        gainSl.setSliderStyle (juce::Slider::LinearHorizontal);
        gainSl.setTextBoxStyle (juce::Slider::TextBoxRight, false, 64, 20);
        gainSl.setRange (0.0, 2.0, 0.001);
        gainSl.setTooltip ("The channel's level");
        gainSl.onValueChange = [this]
        {
            if (sel < 0 || sel >= (int) shown.size()) return;
            if (onGain) onGain (sel, (float) gainSl.getValue());
        };
        gainSl.onDragStart = [this]
        {
            if (sel < 0 || sel >= (int) shown.size()) return;
            if (onGainBegin) onGainBegin (sel);
        };
        gainSl.onDragEnd = [this]
        {
            if (sel < 0 || sel >= (int) shown.size()) return;
            // The slider's notification is asynchronous, so the last tick of a
            // drag can arrive AFTER the drag ended. Committing the final
            // value here - inside the drag's transaction - means that trailing
            // notification finds the value already applied and cannot open a
            // second undo transaction.
            if (onGain) onGain (sel, (float) gainSl.getValue());
            if (onGainEnd) onGainEnd (sel);
        };
        addAndMakeVisible (gainSl);
        gainLab.setFont (upic::type_theme::font (upic::type_theme::look().small));
        gainLab.setText ("Gain", juce::dontSendNotification);
        addAndMakeVisible (gainLab);

        for (auto* b : { &flatBtn, &riseBtn, &fallBtn })
        {
            b->setColour (juce::TextButton::buttonColourId,
                          juce::Colour (upic::control_theme::look().buttonFace));
            addAndMakeVisible (b);
        }
        flatBtn.setName ("chFlatBtn"); riseBtn.setName ("chRiseBtn"); fallBtn.setName ("chFallBtn");
        flatBtn.setTooltip ("A flat channel curve");
        riseBtn.setTooltip ("A curve rising across the page");
        fallBtn.setTooltip ("A curve falling across the page");
        flatBtn.onClick = [this]{ commitPreset (0); };
        riseBtn.onClick = [this]{ commitPreset (1); };
        fallBtn.onClick = [this]{ commitPreset (2); };

        // L3: the channel list scrolls. The piece format allows 16 mixer
        // channels and the list is shorter than that in a small window, so
        // without a scroll bar the channels below the fold could not be
        // reached at all - they could not even be selected.
        listScrollBar.setName ("chScrollBar");
        listScrollBar.setColour (juce::ScrollBar::backgroundColourId,
                                 juce::Colour (upic::list_theme::look().scrollBackground));
        listScrollBar.setColour (juce::ScrollBar::thumbColourId,
                                 juce::Colour (upic::list_theme::look().scrollThumb));
        listScrollBar.setColour (juce::ScrollBar::trackColourId,
                                 juce::Colour (upic::list_theme::look().scrollTrack));
        listScrollBar.setSingleStepSize (1.0);
        listScrollBar.setAutoHide (true);
        listScrollBar.addListener (this);
        addAndMakeVisible (listScrollBar);

        setVisible (false);
    }

    // The toolbar slider theme (the slider is a child of the main component,
    // so the interface checks count it).
    void themeSliders()
    {
        const auto& look = upic::control_theme::look().slider;
        gainSl.setColour (juce::Slider::backgroundColourId,     juce::Colour (look.background));
        gainSl.setColour (juce::Slider::trackColourId,          juce::Colour (look.track));
        gainSl.setColour (juce::Slider::thumbColourId,          juce::Colour (look.thumb));
        gainSl.setColour (juce::Slider::textBoxTextColourId,    juce::Colour (look.text));
        gainSl.setColour (juce::Slider::textBoxOutlineColourId, juce::Colour (look.outline));
    }

    void setChannels (const std::vector<upic::Channel>& bank, int index)
    {
        shown = bank;
        sel = shown.empty() ? -1 : juce::jlimit (0, (int) shown.size() - 1, index);
        const bool on = sel >= 0;
        for (auto* b : { &delBtn, &renameBtn, &flatBtn, &riseBtn, &fallBtn }) b->setEnabled (on);
        nameEd.setEnabled (on);
        muteBtn.setEnabled (on);
        soloBtn.setEnabled (on);
        gainSl.setEnabled (on);
        if (on)
        {
            const auto& c = shown[(size_t) sel];
            nameEd.setText (c.name, false);
            muteBtn.setToggleState (c.muted, juce::dontSendNotification);
            soloBtn.setToggleState (c.solo, juce::dontSendNotification);
            gainSl.setValue (c.gain, juce::dontSendNotification);
        }
        // L3: the list's scroll position follows the bank (a shorter bank
        // cannot stay scrolled past its end) and the selected channel stays
        // in sight.
        listScroll = juce::jlimit (0, maxListScroll(), listScroll);
        ensureSelectionVisible();
        updateListScrollBar();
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
        const auto r = upic::overlay_card::cardFor (upic::overlay_card::Shell::Channel,
                                                    getWidth(), getHeight());
        return juce::Rectangle<int> (r.x, r.y, r.w, r.h);
    }
    // The channel column: the list, then the New / Delete row under it.
    juce::Rectangle<int> listColumn() const
    {
        auto inner = cardRect().reduced (upic::overlay_card::kPaddingX, upic::overlay_card::kPaddingY);
        inner.removeFromTop (titleH);
        inner.removeFromBottom (bottomH);
        return inner.removeFromLeft (listW);
    }

    // How many rows fit in the list (the paint starts the rows 2 px down).
    int visibleRows() const
    {
        auto l = listColumn();
        l.removeFromBottom (listButtonH + 4);
        return juce::jmax (1, (l.getHeight() - 2) / rowH);
    }

    // L3: does the list need a scroll bar?
    bool listOverflows() const { return (int) shown.size() > visibleRows(); }
    int maxListScroll() const { return juce::jmax (0, (int) shown.size() - visibleRows()); }

    // The rows' area. The scroll bar takes a slice off its right edge when
    // the list overflows.
    juce::Rectangle<int> listRect() const
    {
        auto l = listColumn();
        l.removeFromBottom (listButtonH + 4);
        if (listOverflows()) l.removeFromRight (scrollW);
        return l;
    }

    // The scroll bar's own area (the right edge of the channel column).
    juce::Rectangle<int> scrollBarRect() const
    {
        auto l = listColumn();
        l.removeFromBottom (listButtonH + 4);
        return l.removeFromRight (scrollW);
    }

    juce::Rectangle<float> plotRect() const
    {
        auto inner = cardRect().reduced (upic::overlay_card::kPaddingX, upic::overlay_card::kPaddingY);
        inner.removeFromTop (titleH);
        inner.removeFromBottom (bottomH + presetBarHeight());
        inner.removeFromLeft (listW + upic::ui_metrics::listDetailGutter);
        inner.removeFromTop (2 * upic::ui_metrics::controlRow); // gain + mute/solo rows
        return inner.toFloat();
    }

    // P4: the three gain-curve presets keep their own widths (a caption fits
    // each one), so below the row they need the bar wraps rather than letting
    // the last preset leave the card.
    static constexpr int presetOneRowWidth = 56 + upic::ui_metrics::rowGap
                                           + 84 + upic::ui_metrics::rowGap + 84;

    bool presetBarWraps() const
    {
        auto inner = cardRect().reduced (upic::overlay_card::kPaddingX,
                                         upic::overlay_card::kPaddingY);
        inner.removeFromTop (titleH);
        inner.removeFromBottom (bottomH);
        inner.removeFromLeft (listW + upic::ui_metrics::listDetailGutter);
        return inner.getWidth() < presetOneRowWidth;
    }

    int presetBarHeight() const
    {
        return presetBarWraps() ? 2 * presetH + upic::ui_metrics::rowGap : presetH;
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
        g.drawText ("Mixer channels", card.reduced (18, 0).removeFromTop (titleH),
                    juce::Justification::centredLeft);

        auto list = listRect();
        g.setColour (juce::Colour (upic::list_theme::look().fill));
        g.fillRect (list);
        g.setColour (juce::Colour (upic::list_theme::look().border));
        g.drawRect (list, upic::list_theme::look().borderWidth);
        for (int i = listScroll; i < (int) shown.size(); ++i)
        {
            // L3: the first visible row is the one the list is scrolled to.
            auto row = juce::Rectangle<int> (list.getX() + 2,
                                             list.getY() + 2 + (i - listScroll) * rowH,
                                             list.getWidth() - 4, rowH);
            if (! list.contains (row)) break;
            const auto& c = shown[(size_t) i];
            if (i == sel) { g.setColour (juce::Colour (upic::list_theme::look().selectedRow)); g.fillRect (row); }
            g.setColour (c.colour);
            g.fillRect (row.removeFromLeft (10).reduced (2, 5));
            g.setColour (juce::Colour (upic::text_theme::look().row));
            g.setFont (upic::type_theme::font (upic::type_theme::look().body));
            juce::String t = c.name;
            if (c.muted) t += " M";
            if (c.solo) t += " S";
            g.drawText (t, row.reduced (6, 0), juce::Justification::centredLeft, true);
        }
        if (shown.empty())
        {
            g.setColour (juce::Colour (upic::text_theme::look().muted));
            g.setFont (upic::type_theme::font (upic::type_theme::look().small));
            g.drawFittedText ("No channels. Arcs play on Main.\nPress New to add one.",
                              list.reduced (10), juce::Justification::centred, 3);
        }

        const auto plot = plotRect();
        g.setColour (juce::Colour (upic::canvas_theme::look().overlay.fill));
        g.fillRect (plot);
        g.setColour (juce::Colour (upic::canvas_theme::look().overlay.border));
        g.drawRect (plot, upic::canvas_theme::look().borderWidth);
        g.setColour (juce::Colour (upic::plot_theme::look().gridLine));
        for (int q = 1; q < 4; ++q)
            g.drawHorizontalLine ((int) (plot.getY() + plot.getHeight() * (float) q / 4.0f),
                                  plot.getX(), plot.getRight());
        const std::vector<upic::EnvPoint>* pts = nullptr;
        if (dragging) pts = &dragPts;
        else if (sel >= 0 && sel < (int) shown.size() && ! shown[(size_t) sel].envelope.empty())
            pts = &shown[(size_t) sel].envelope;
        if (pts != nullptr)
        {
            juce::Path path;
            path.startNewSubPath (xFor ((*pts)[0].x), yFor ((*pts)[0].y));
            for (size_t i = 1; i < pts->size(); ++i)
                path.lineTo (xFor ((*pts)[i].x), yFor ((*pts)[i].y));
            g.setColour (juce::Colour (upic::plot_theme::look().curve));
            g.strokePath (path, juce::PathStrokeType (2.0f));
        }
        else
        {
            g.setColour (juce::Colour (upic::plot_theme::look().reference));
            g.drawHorizontalLine ((int) yFor (1.0f), plot.getX(), plot.getRight());
        }
        g.setColour (juce::Colour (upic::text_theme::look().muted));
        g.setFont (upic::type_theme::font (upic::type_theme::look().caption));
        g.drawText ("channel gain curve (draw, or use a preset)",
                    juce::Rectangle<float> (plot.getX(), plot.getBottom() + 2.0f,
                                            plot.getWidth(), 12.0f),
                    juce::Justification::centredLeft);
    }

    void resized() override
    {
        auto inner = cardRect().reduced (upic::overlay_card::kPaddingX, upic::overlay_card::kPaddingY);
        inner.removeFromTop (titleH);
        auto bottom = inner.removeFromBottom (bottomH).reduced (0, 4);
        inner.removeFromLeft (listW + upic::ui_metrics::listDetailGutter); // the channel column and the gap

        // L3: the New / Delete row sits at the BOTTOM of the channel column,
        // so it stays where it is however many channels the bank has (it
        // used to follow the last row and could leave the card).
        auto lrow = listColumn().removeFromBottom (listButtonH);
        newBtn.setBounds (lrow.removeFromLeft (58));
        lrow.removeFromLeft (4);
        delBtn.setBounds (lrow.removeFromLeft (54));

        // the scroll bar (it hides itself when the list fits)
        listScroll = juce::jlimit (0, maxListScroll(), listScroll);
        listScrollBar.setBounds (scrollBarRect());
        updateListScrollBar();

        closeBtn.setBounds (bottom.removeFromRight (upic::ui_metrics::closeButton));
        bottom.removeFromRight (upic::ui_metrics::sectionGap);
        renameBtn.setBounds (bottom.removeFromRight (66));
        nameEd.setBounds (bottom.removeFromLeft (juce::jmin (180, bottom.getWidth() - 80)));

        auto gainRow = inner.removeFromTop (upic::ui_metrics::controlRow);
        gainLab.setBounds (gainRow.removeFromLeft (upic::ui_metrics::labelColumnNarrow));
        gainSl.setBounds (gainRow.removeFromLeft (juce::jmin (260, gainRow.getWidth())));
        auto ms = inner.removeFromTop (upic::ui_metrics::controlRow);
        muteBtn.setBounds (ms.removeFromLeft (upic::ui_metrics::muteSoloWide));
        ms.removeFromLeft (upic::ui_metrics::rowGap);
        soloBtn.setBounds (ms.removeFromLeft (upic::ui_metrics::muteSoloWide));
        auto presetsBar = inner.removeFromBottom (presetBarHeight());
        auto place = [&] (juce::Rectangle<int> row)
        {
            flatBtn.setBounds (row.removeFromLeft (56));
            row.removeFromLeft (upic::ui_metrics::rowGap);
            riseBtn.setBounds (row.removeFromLeft (84));
            row.removeFromLeft (upic::ui_metrics::rowGap);
            fallBtn.setBounds (row.removeFromLeft (84));
        };
        if (! presetBarWraps())
        {
            place (presetsBar.reduced (0, 4));
        }
        else
        {
            // P4: below the measured row width the presets wrap rather than
            // let the last one leave the card.
            auto row1 = presetsBar.removeFromTop (presetH).reduced (0, 4);
            flatBtn.setBounds (row1.removeFromLeft (56));
            row1.removeFromLeft (upic::ui_metrics::rowGap);
            riseBtn.setBounds (row1.removeFromLeft (84));
            presetsBar.removeFromTop (upic::ui_metrics::rowGap);
            auto row2 = presetsBar.removeFromTop (presetH).reduced (0, 4);
            fallBtn.setBounds (row2.removeFromLeft (84));
        }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (! cardRect().contains (e.getPosition())) { close(); return; }
        auto list = listRect();
        if (list.contains (e.getPosition()))
        {
            // L3: the row under the pointer is counted from the list's
            // scroll position, so a scrolled list selects the row that is
            // really there.
            const int i = listScroll
                        + (e.getPosition().y - list.getY() - 2) / rowH;
            if (i >= 0 && i < (int) shown.size())
            {
                sel = i;
                if (onSelectIndex) onSelectIndex (sel);
                setChannels (shown, sel);
            }
            return;
        }
        if (plotRect().contains (e.position) && sel >= 0)
        {
            dragging = true;
            dragPts = shown[(size_t) sel].envelope;
            pushCurvePoint (pointAt (e.position));
            repaint();
        }
    }

    // L3: the wheel scrolls the list. JUCE reports a wheel notch as a
    // fraction (about 0.23 on Windows), so the deltas are accumulated.
    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& d) override
    {
        if (! listOverflows()) return;
        if (! listRect().contains (e.getPosition())) return;
        wheelDelta += d.deltaY * 4.5f;
        const int steps = (int) wheelDelta;
        if (steps == 0) return;
        wheelDelta -= (float) steps;
        scrollListTo (listScroll - steps);
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (! dragging || sel < 0 || sel >= (int) shown.size()) return;
        pushCurvePoint (pointAt (e.position));
        repaint();
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        if (! dragging) return;
        dragging = false;
        if (sel < 0 || sel >= (int) shown.size()) { dragPts.clear(); return; }
        if (dragPts.size() >= 2 && onCurve) onCurve (sel, dragPts);
        shown[(size_t) sel].envelope = dragPts;
        dragPts.clear();
        repaint();
    }

    bool keyPressed (const juce::KeyPress& k) override
    {
        if (k.getKeyCode() == juce::KeyPress::escapeKey) { close(); return true; }
        return false;
    }

    // L3: the selftest checks that the list really scrolls.

private:
    static constexpr int titleH = upic::ui_metrics::panelTitle;
    static constexpr int bottomH = upic::ui_metrics::actionRow;
    static constexpr int listW = upic::ui_metrics::listWidth;
    static constexpr int rowH = upic::ui_metrics::listRow;
    static constexpr int presetH = upic::ui_metrics::presetRow;
    // L3: the New / Delete row under the channel list, and the scroll bar's
    // width.
    static constexpr int listButtonH = upic::ui_metrics::listButton;
    static constexpr int scrollW = 12;
    // The piece format's cap for an envelope's points. The drawn channel
    // curve is an envelope, so it obeys the same cap.
    static constexpr int maxCurvePoints = upic::limits::kMaxPointsPerEnvelope;

    // L3: the scroll bar and the list's scroll position (the first visible
    // row).
    juce::ScrollBar listScrollBar { true };
    int listScroll = 0;
    float wheelDelta = 0.0f;   // the wheel's not-yet-applied fraction

    // L3: the scroll bar moved - the list follows it.
    void scrollBarMoved (juce::ScrollBar*, double newRangeStart) override
    {
        listScroll = juce::jlimit (0, maxListScroll(), (int) newRangeStart);
        repaint();
    }

    // Move the list's scroll position (and the scroll bar with it).
    void scrollListTo (int row)
    {
        const int target = juce::jlimit (0, maxListScroll(), row);
        if (target == listScroll) return;
        listScroll = target;
        updateListScrollBar();
        repaint();
    }

    // Keep the selected channel in sight.
    void ensureSelectionVisible()
    {
        if (sel < 0) return;
        if (sel < listScroll) scrollListTo (sel);
        else if (sel >= listScroll + visibleRows()) scrollListTo (sel - visibleRows() + 1);
    }

    // The scroll bar's range follows the bank and the panel's height.
    void updateListScrollBar()
    {
        listScrollBar.setRangeLimits (0.0, (double) shown.size());
        listScrollBar.setCurrentRange ((double) listScroll,
                                       (double) visibleRows(),
                                       juce::dontSendNotification);
        listScrollBar.setVisible (true);   // it hides itself when it fits
    }

    void commitRename()
    {
        if (sel < 0 || sel >= (int) shown.size()) return;
        const auto n = nameEd.getText().trim();
        if (n.isEmpty()) return;
        if (onRename) onRename (sel, n);
    }
    void commitMuteSolo()
    {
        if (sel < 0 || sel >= (int) shown.size()) return;
        if (onMuteSolo) onMuteSolo (sel, muteBtn.getToggleState(), soloBtn.getToggleState());
    }

    upic::curve_plot::Plot curvePlot() const
    {
        const auto r = plotRect();
        return { r.getX(), r.getY(), r.getWidth(), r.getHeight() };
    }

    upic::EnvPoint pointAt (juce::Point<float> p) const
    {
        const auto plot = curvePlot();
        upic::EnvPoint pt;
        pt.x = upic::curve_plot::normX (plot, p.x);
        pt.y = upic::curve_plot::normY (plot, p.y);
        return pt;
    }
    // The curve's point count is capped (the piece format's limit - the
    // loader truncates a longer curve, so a curve that grew past the cap
    // would silently change when the piece was reloaded). The cap is kept by
    // DECIMATING: every second point is dropped, so the curve keeps its shape
    // instead of being cut off at the cap.
    void pushCurvePoint (const upic::EnvPoint& pt)
    {
        if ((int) dragPts.size() >= maxCurvePoints)
        {
            std::vector<upic::EnvPoint> kept;
            kept.reserve (dragPts.size() / 2 + 2);
            for (size_t i = 0; i < dragPts.size(); i += 2)
                kept.push_back (dragPts[i]);
            dragPts.swap (kept);
        }
        dragPts.push_back (pt);
        std::sort (dragPts.begin(), dragPts.end(),
                   [] (const upic::EnvPoint& a, const upic::EnvPoint& b) { return a.x < b.x; });
    }
    float xFor (float x) const
    {
        return upic::curve_plot::xFor (curvePlot(), x);
    }
    float yFor (float y) const
    {
        return upic::curve_plot::yFor (curvePlot(), y);
    }
    void commitPreset (int p)
    {
        if (sel < 0 || sel >= (int) shown.size()) return;
        std::vector<upic::EnvPoint> pts;
        if (p == 1)      pts = { { 0.0f, 0.0f }, { 1.0f, 1.0f } };
        else if (p == 2) pts = { { 0.0f, 1.0f }, { 1.0f, 0.0f } };
        if (onCurve) onCurve (sel, pts);
        shown[(size_t) sel].envelope = pts;
        repaint();
    }
    std::vector<upic::Channel> shown;
    int sel = -1;

    juce::TextButton newBtn { "New" }, delBtn { "Del" }, renameBtn { "Rename" },
                     closeBtn { "Close" }, muteBtn { "Mute" }, soloBtn { "Solo" },
                     flatBtn { "Flat" }, riseBtn { "Rise" }, fallBtn { "Fall" };
    std::vector<upic::EnvPoint> dragPts;
    bool dragging = false;
    juce::TextEditor nameEd;
    juce::Slider gainSl;
    juce::Label gainLab;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ChannelPanel)
};