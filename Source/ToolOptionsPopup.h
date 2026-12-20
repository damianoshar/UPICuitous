#pragma once

//==============================================================================
// D2: the tool options popup.
//
// The toolbar keeps its three frequent view toggles (they join the Tools flow
// group, which wraps inside itself). The rest of the drawing tools' options -
// today the shape and generator selector and its parameters - live here, in a
// compact card over the canvas. The card is the same overlay-card shell the
// other in-app panels use: a backdrop, a centred card, a tap on the backdrop
// (or Escape) dismisses it, and the controls wear the P2/P5/P6/P9/P10 tokens.
//
// The popup owns no document state. It edits the ShapeSettings value it is
// given and tells the app when they change; the app hands them to the score
// editor and saves them through the session-settings pattern.
//==============================================================================

#include <JuceHeader.h>

#include "OverlayCard.h"
#include "CardTheme.h"
#include "TextTheme.h"
#include "TypeTheme.h"
#include "UiMetrics.h"
#include "SurfaceTheme.h"
#include "UpicButtonIcons.h"
#include "DrawShapes.h"

struct ToolOptionsPopup : juce::Component
{
    static constexpr int titleH = 28;

    ToolOptionsPopup()
    {
        // P10: this shell is a card.
        upic::buttonIcons::declareSurfaceRole (*this,
            upic::ui_metrics::surface_roles::card);

        kindBox.setName ("toolShapeBox");
        kindBox.setTooltip ("The Shape tool's analytic shape or generator.");
        for (int i = 0; i < (int) upic::draw_shapes::Kind::count; ++i)
            kindBox.addItem (upic::draw_shapes::kindName ((upic::draw_shapes::Kind) i), i + 1);

        directionBox.setName ("toolDirectionBox");
        directionBox.setTooltip ("Oscillators invert below; the random walk drifts up or down.");
        directionBox.addItem ("Level", 1);
        directionBox.addItem ("Up", 2);
        directionBox.addItem ("Down", 3);

        cyclesSlider.setName ("toolCyclesSlider");
        cyclesSlider.setSliderStyle (juce::Slider::LinearHorizontal);
        cyclesSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 52, 20);
        cyclesSlider.setNumDecimalPlacesToDisplay (0);
        cyclesSlider.setRange (1.0, 32.0, 1.0);
        cyclesSlider.setTooltip ("The number of cycles across the drag.");

        phaseSlider.setName ("toolPhaseSlider");
        phaseSlider.setSliderStyle (juce::Slider::LinearHorizontal);
        phaseSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 52, 20);
        phaseSlider.setNumDecimalPlacesToDisplay (2);
        phaseSlider.setRange (0.0, 1.0, 0.01);
        phaseSlider.setTooltip ("The waveform's phase, in turns.");

        seedSlider.setName ("toolSeedSlider");
        seedSlider.setSliderStyle (juce::Slider::LinearHorizontal);
        seedSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 64, 20);
        seedSlider.setNumDecimalPlacesToDisplay (0);
        seedSlider.setRange (1.0, 1000000000.0, 1.0);
        seedSlider.setTooltip ("The random walk's seed: the same seed draws the same walk.");

        walkStepSlider.setName ("toolWalkStepSlider");
        walkStepSlider.setSliderStyle (juce::Slider::LinearHorizontal);
        walkStepSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 52, 20);
        walkStepSlider.setNumDecimalPlacesToDisplay (2);
        walkStepSlider.setRange (0.01, 1.0, 0.01);
        walkStepSlider.setTooltip ("The random walk's step, as a share of half the box.");

        doneBtn.setName ("toolOptionsDoneBtn");
        doneBtn.setButtonText ("Done");
        upic::buttonIcons::declareRole (doneBtn,
            upic::ui_metrics::control_roles::primaryAction);
        doneBtn.onClick = [this]
        {
            if (onDismiss != nullptr) onDismiss();
        };

        auto addRow = [this] (juce::Label& label, juce::Component& control,
                              const juce::String& text)
        {
            addAndMakeVisible (label);
            addAndMakeVisible (control);
            label.setName (control.getName() + "Label");
            label.setText (text, juce::dontSendNotification);
            label.setJustificationType (juce::Justification::centredRight);
            label.setFont (upic::type_theme::font (upic::type_theme::look().section));
            label.setColour (juce::Label::textColourId,
                             juce::Colour (upic::text_theme::look().strong));
        };

        addRow (kindLab, kindBox, "Shape");
        addRow (cyclesLab, cyclesSlider, "Cycles");
        addRow (phaseLab, phaseSlider, "Phase");
        addRow (seedLab, seedSlider, "Seed");
        addRow (walkStepLab, walkStepSlider, "Walk step");
        addRow (directionLab, directionBox, "Direction");
        addAndMakeVisible (doneBtn);

        auto changed = [this]
        {
            if (updating) return;
            if (onSettingsChanged != nullptr) onSettingsChanged();
        };
        kindBox.onChange = changed;
        directionBox.onChange = changed;
        cyclesSlider.onValueChange = changed;
        phaseSlider.onValueChange = changed;
        seedSlider.onValueChange = changed;
        walkStepSlider.onValueChange = changed;

        setSettings (upic::draw_shapes::ShapeSettings{});
    }

    /** The card's rectangle inside the window. */
    juce::Rectangle<int> cardRect() const
    {
        const auto r = upic::overlay_card::cardFor (upic::overlay_card::Shell::ToolOptions,
                                                    getWidth(), getHeight());
        return juce::Rectangle<int> (r.x, r.y, r.w, r.h);
    }

    static int itemIdForKind (upic::draw_shapes::Kind k) noexcept
    {
        return juce::jlimit (1, (int) upic::draw_shapes::Kind::count, (int) k + 1);
    }

    static upic::draw_shapes::Kind kindForItemId (int id) noexcept
    {
        return (upic::draw_shapes::Kind) juce::jlimit (
            0, (int) upic::draw_shapes::Kind::count - 1, id - 1);
    }

    void setSettings (const upic::draw_shapes::ShapeSettings& s)
    {
        updating = true;
        kindBox.setSelectedId (itemIdForKind (s.kind), juce::dontSendNotification);
        cyclesSlider.setValue (juce::jlimit (1.0, 32.0, s.cycles), juce::dontSendNotification);
        phaseSlider.setValue (juce::jlimit (0.0, 1.0, s.phase), juce::dontSendNotification);
        seedSlider.setValue (juce::jlimit (1, 1000000000, s.seed), juce::dontSendNotification);
        walkStepSlider.setValue (juce::jlimit (0.01, 1.0, s.walkStep), juce::dontSendNotification);
        directionBox.setSelectedId (s.direction > 0 ? 2 : s.direction < 0 ? 3 : 1,
                                    juce::dontSendNotification);
        updating = false;
        updateEnabled();
        repaint();
    }

    upic::draw_shapes::ShapeSettings getSettings() const
    {
        upic::draw_shapes::ShapeSettings s;
        s.kind = kindForItemId (kindBox.getSelectedId());
        s.cycles = cyclesSlider.getValue();
        s.phase = phaseSlider.getValue();
        s.seed = (int) std::lround (seedSlider.getValue());
        s.walkStep = walkStepSlider.getValue();
        const int dir = directionBox.getSelectedId();
        s.direction = dir == 2 ? 1 : dir == 3 ? -1 : 0;
        return s;
    }

    void paint (juce::Graphics& g) override
    {
        // R5.12: the card's frame is the theme's frame.
        // P10: the card's surface and title step are its role's style.
        const auto& cardStyle = upic::surface_theme::styleFor (
            upic::ui_metrics::surface_roles::card);
        g.fillAll (juce::Colour (upic::card_theme::look().backdrop));

        const auto card = cardRect();
        g.setColour (juce::Colour (cardStyle.colour));
        g.fillRoundedRectangle (card.toFloat(), upic::card_theme::look().radius);
        g.setColour (juce::Colour (upic::card_theme::look().border));
        g.drawRoundedRectangle (card.toFloat().reduced (upic::card_theme::look().borderInset),
                                upic::card_theme::look().radius,
                                upic::card_theme::look().borderWidth);

        g.setFont (upic::type_theme::font (cardStyle.type));
        g.setColour (juce::Colour (upic::card_theme::look().title));
        g.drawText ("Tool options", card.reduced (12, 0).removeFromTop (titleH),
                    juce::Justification::centredLeft);
    }

    void resized() override
    {
        auto inner = cardRect().reduced (upic::overlay_card::kPaddingX,
                                         upic::overlay_card::kPaddingY);
        inner.removeFromTop (titleH);

        const int labelW = upic::ui_metrics::labelColumnWide;
        const int rowH = upic::ui_metrics::controlRow;
        const int gap = upic::ui_metrics::rowGap;

        auto placeRow = [&inner, labelW, rowH, gap] (juce::Label& label,
                                                     juce::Component& control)
        {
            auto row = inner.removeFromTop (rowH);
            label.setBounds (row.removeFromLeft (labelW));
            control.setBounds (row);
            inner.removeFromTop (gap);
        };

        placeRow (kindLab, kindBox);
        placeRow (cyclesLab, cyclesSlider);
        placeRow (phaseLab, phaseSlider);
        placeRow (seedLab, seedSlider);
        placeRow (walkStepLab, walkStepSlider);
        placeRow (directionLab, directionBox);

        auto buttonRow = inner.removeFromBottom (upic::ui_metrics::overlayButtonRow);
        doneBtn.setBounds (buttonRow.removeFromRight (upic::ui_metrics::overlayOkButtonWidth));
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        // a tap on the backdrop dismisses the popup
        if (! cardRect().contains (e.getPosition()) && onDismiss != nullptr)
            onDismiss();
    }

    bool keyPressed (const juce::KeyPress& k) override
    {
        if (k.getKeyCode() == juce::KeyPress::escapeKey && onDismiss != nullptr)
        {
            onDismiss();
            return true;
        }
        return false;
    }

    std::function<void()> onDismiss;
    std::function<void()> onSettingsChanged;

    juce::ComboBox kindBox, directionBox;
    juce::Slider cyclesSlider, phaseSlider, seedSlider, walkStepSlider;
    juce::TextButton doneBtn;

private:
    void updateEnabled()
    {
        const auto kind = kindForItemId (kindBox.getSelectedId());
        const bool oscillator = upic::draw_shapes::isGenerator (kind)
                                && kind != upic::draw_shapes::Kind::RandomWalk;
        const bool walk = kind == upic::draw_shapes::Kind::RandomWalk;
        cyclesSlider.setEnabled (oscillator);
        phaseSlider.setEnabled (oscillator);
        seedSlider.setEnabled (walk);
        walkStepSlider.setEnabled (walk);
        directionBox.setEnabled (oscillator || walk);
    }

    juce::Label kindLab, cyclesLab, phaseLab, seedLab, walkStepLab, directionLab;
    bool updating = false;
};
