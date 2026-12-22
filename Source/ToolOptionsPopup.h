#pragma once

//==============================================================================
// D2/D4: the tool options popup.
//
// The toolbar keeps its three frequent view toggles (they join the Tools flow
// group, which wraps inside itself). The rest of the drawing tools' options -
// the shape and generator selector and its parameters, and the symmetry and
// harmonic brush - live here, in a compact card over the canvas. The card is
// the same overlay-card shell the other in-app panels use: a backdrop, a
// centred card, a tap on the backdrop (or Escape) dismisses it, and the
// controls wear the P2/P5/P6/P9/P10 tokens.
//
// The popup owns no document state. It edits the ShapeSettings and
// SymmetrySettings values it is given and tells the app when they change; the
// app hands them to the score editor and saves them through the
// session-settings pattern.
//==============================================================================

#include <JuceHeader.h>

#include "OverlayCard.h"
#include "CardTheme.h"
#include "ControlTheme.h"
#include "TextTheme.h"
#include "TypeTheme.h"
#include "UiMetrics.h"
#include "SurfaceTheme.h"
#include "UpicButtonIcons.h"
#include "DrawShapes.h"
#include "SymmetryBrush.h"
#include "StampBrush.h"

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

        // D4: the symmetry and harmonic brush.
        symmetryBox.setName ("toolSymmetryBox");
        symmetryBox.setTooltip ("Mirror the stroke in time, in pitch, or both.");
        for (int i = 0; i < (int) upic::symmetry::Mode::count; ++i)
            symmetryBox.addItem (upic::symmetry::modeName ((upic::symmetry::Mode) i), i + 1);

        axisToggle.setName ("toolSymmetryAxisToggle");
        axisToggle.setButtonText ("Custom");
        axisToggle.setTooltip ("Put the mirror axes at the sliders' positions instead of the page's centre.");
        upic::buttonIcons::declareToggleRole (axisToggle,
            upic::ui_metrics::control_roles::parameterSwitch,
            "the mirror axes sit where the sliders put them",
            "the mirror axes sit at the page's centre");
        axisToggle.setColour (juce::ToggleButton::textColourId,
                              juce::Colour (upic::text_theme::look().strong));
        axisToggle.setColour (juce::ToggleButton::tickColourId,
                              juce::Colour (upic::text_theme::look().accent));

        axisTimeSlider.setName ("toolAxisTimeSlider");
        axisTimeSlider.setSliderStyle (juce::Slider::LinearHorizontal);
        axisTimeSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 52, 20);
        axisTimeSlider.setNumDecimalPlacesToDisplay (2);
        axisTimeSlider.setRange (0.0, 1.0, 0.01);
        axisTimeSlider.setTooltip ("The time mirror's axis, from the page's start to its end.");

        axisPitchSlider.setName ("toolAxisPitchSlider");
        axisPitchSlider.setSliderStyle (juce::Slider::LinearHorizontal);
        axisPitchSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 52, 20);
        axisPitchSlider.setNumDecimalPlacesToDisplay (2);
        axisPitchSlider.setRange (0.0, 1.0, 0.01);
        axisPitchSlider.setTooltip ("The pitch mirror's axis, from the lowest pitch to the highest.");

        harmonicsEdit.setName ("toolHarmonicsEdit");
        harmonicsEdit.setTooltip ("Semitone offsets for harmonic copies: 12 octave, 7 fifth, -5 fourth below. Comma-separated.");
        harmonicsEdit.setMultiLine (false);
        harmonicsEdit.setReturnKeyStartsNewLine (false);
        harmonicsEdit.setTextToShowWhenEmpty ("12, 7",
            juce::Colour (upic::text_theme::look().placeholder));
        harmonicsEdit.setFont (upic::type_theme::font (upic::type_theme::look().body));
        {
            const auto& ed = upic::control_theme::look().editor;
            harmonicsEdit.setColour (juce::TextEditor::backgroundColourId,
                                     juce::Colour (ed.background));
            harmonicsEdit.setColour (juce::TextEditor::textColourId,
                                     juce::Colour (ed.text));
            harmonicsEdit.setColour (juce::TextEditor::outlineColourId,
                                     juce::Colour (ed.outline));
            harmonicsEdit.setColour (juce::TextEditor::highlightColourId,
                                     juce::Colour (ed.highlight));
        }

        // D5: the stamp and repeat brush.
        stampSpacingModeBox.setName ("toolStampSpacingModeBox");
        stampSpacingModeBox.setTooltip ("Measure the stamp spacing in seconds or in time-grid steps.");
        stampSpacingModeBox.addItem ("Seconds", 1);
        stampSpacingModeBox.addItem ("Grid steps", 2);

        stampSpacingSlider.setName ("toolStampSpacingSlider");
        stampSpacingSlider.setSliderStyle (juce::Slider::LinearHorizontal);
        stampSpacingSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 60, 20);
        stampSpacingSlider.setTooltip ("The time spacing between repeated stamp copies.");

        stampFollowPitchToggle.setName ("toolStampFollowPitchToggle");
        stampFollowPitchToggle.setButtonText ("Follow");
        stampFollowPitchToggle.setTooltip ("Each repeated copy follows the pointer's pitch instead of keeping the first copy's transposition.");
        upic::buttonIcons::declareToggleRole (stampFollowPitchToggle,
            upic::ui_metrics::control_roles::parameterSwitch,
            "each repeated copy follows the pointer's pitch",
            "every copy keeps the first copy's pitch");
        stampFollowPitchToggle.setColour (juce::ToggleButton::textColourId,
                                          juce::Colour (upic::text_theme::look().strong));
        stampFollowPitchToggle.setColour (juce::ToggleButton::tickColourId,
                                          juce::Colour (upic::text_theme::look().accent));

        stampMaxCopiesSlider.setName ("toolStampMaxCopiesSlider");
        stampMaxCopiesSlider.setSliderStyle (juce::Slider::LinearHorizontal);
        stampMaxCopiesSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 52, 20);
        stampMaxCopiesSlider.setNumDecimalPlacesToDisplay (0);
        stampMaxCopiesSlider.setRange (upic::stamp::kMinMaxCopies,
                                       upic::stamp::kMaxMaxCopies, 1.0);
        stampMaxCopiesSlider.setTooltip ("The most copies one stamp gesture may place.");

        // D7: the snap section's geometry magnet toggle (session view
        // preference, mirrored by the quick toggle in the Tools card).
        snapToGeometryToggle.setName ("toolSnapToGeometryToggle");
        snapToGeometryToggle.setButtonText ("Snap to geometry");
        snapToGeometryToggle.setTooltip ("Snap drawing to arc points, guide lines, the playhead, zone borders and page edges.");
        upic::buttonIcons::declareToggleRole (snapToGeometryToggle,
            upic::ui_metrics::control_roles::parameterSwitch,
            "drawing snaps to nearby geometry",
            "drawing uses the grid only");
        snapToGeometryToggle.setColour (juce::ToggleButton::textColourId,
                                        juce::Colour (upic::text_theme::look().strong));
        snapToGeometryToggle.setColour (juce::ToggleButton::tickColourId,
                                        juce::Colour (upic::text_theme::look().accent));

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
        addRow (symmetryLab, symmetryBox, "Symmetry");
        addRow (axisToggleLab, axisToggle, "Axis");
        addRow (axisTimeLab, axisTimeSlider, "Axis time");
        addRow (axisPitchLab, axisPitchSlider, "Axis pitch");
        addRow (harmonicsLab, harmonicsEdit, "Harmonics");
        addRow (stampSpacingModeLab, stampSpacingModeBox, "Stamp spacing");
        addRow (stampSpacingLab, stampSpacingSlider, "Spacing");
        addRow (stampFollowPitchLab, stampFollowPitchToggle, "Follow pitch");
        addRow (stampMaxCopiesLab, stampMaxCopiesSlider, "Max copies");
        addRow (snapToGeometryLab, snapToGeometryToggle, "Snap");
        addAndMakeVisible (doneBtn);
        referenceBtn.setName ("toolReferenceLayersBtn");
        referenceBtn.setTooltip ("Show onion-skin and tracing image controls.");
        referenceBtn.onClick = [this] { if (onReferenceLayers) onReferenceLayers(); };
        addAndMakeVisible (referenceBtn);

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
        symmetryBox.onChange = changed;
        axisToggle.onClick = [this, changed]
        {
            updateEnabled();
            changed();
        };
        axisTimeSlider.onValueChange = changed;
        axisPitchSlider.onValueChange = changed;
        harmonicsEdit.onTextChange = changed;
        stampSpacingModeBox.onChange = [this, changed]
        {
            applyStampSpacingRange();
            changed();
        };
        stampSpacingSlider.onValueChange = [this, changed]
        {
            if (! updating)
            {
                if (stampSpacingModeBox.getSelectedId() == 2)
                    stampStepsValue = (int) std::lround (stampSpacingSlider.getValue());
                else
                    stampSecondsValue = stampSpacingSlider.getValue();
            }
            changed();
        };
        stampFollowPitchToggle.onClick = changed;
        stampMaxCopiesSlider.onValueChange = changed;
        snapToGeometryToggle.onClick = changed;

        setSettings (upic::draw_shapes::ShapeSettings{});
        setSymmetrySettings (upic::symmetry::SymmetrySettings{});
        setStampSettings (upic::stamp::StampSettings{});
        setSnapToGeometry (false);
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

    static int itemIdForMode (upic::symmetry::Mode m) noexcept
    {
        return juce::jlimit (1, (int) upic::symmetry::Mode::count, (int) m + 1);
    }

    static upic::symmetry::Mode modeForItemId (int id) noexcept
    {
        return (upic::symmetry::Mode) juce::jlimit (
            0, (int) upic::symmetry::Mode::count - 1, id - 1);
    }

    void setSymmetrySettings (const upic::symmetry::SymmetrySettings& s)
    {
        updating = true;
        symmetryBox.setSelectedId (itemIdForMode (s.mode), juce::dontSendNotification);
        axisToggle.setToggleState (s.customAxis, juce::dontSendNotification);
        axisTimeSlider.setValue (juce::jlimit (0.0, 1.0, s.axisTime), juce::dontSendNotification);
        axisPitchSlider.setValue (juce::jlimit (0.0, 1.0, s.axisPitch), juce::dontSendNotification);
        harmonicsEdit.setText (
            juce::String (upic::symmetry::intervalText (
                upic::symmetry::normaliseIntervals (s.intervals))),
            false);
        updating = false;
        updateEnabled();
        repaint();
    }

    upic::symmetry::SymmetrySettings getSymmetrySettings() const
    {
        upic::symmetry::SymmetrySettings s;
        s.mode = modeForItemId (symmetryBox.getSelectedId());
        s.customAxis = axisToggle.getToggleState();
        s.axisTime = axisTimeSlider.getValue();
        s.axisPitch = axisPitchSlider.getValue();
        s.intervals = upic::symmetry::parseIntervals (harmonicsEdit.getText().toStdString());
        return s;
    }

    static int itemIdForSpacingMode (upic::stamp::SpacingMode m) noexcept
    {
        return juce::jlimit (1, (int) upic::stamp::SpacingMode::count, (int) m + 1);
    }

    static upic::stamp::SpacingMode spacingModeForItemId (int id) noexcept
    {
        return (upic::stamp::SpacingMode) juce::jlimit (
            0, (int) upic::stamp::SpacingMode::count - 1, id - 1);
    }

    void setStampSettings (const upic::stamp::StampSettings& s)
    {
        updating = true;
        const auto n = upic::stamp::normalise (s);
        stampSpacingModeBox.setSelectedId (itemIdForSpacingMode (n.spacingMode),
                                           juce::dontSendNotification);
        stampSecondsValue = n.spacingSeconds;
        stampStepsValue = n.spacingSteps;
        applyStampSpacingRange();
        stampFollowPitchToggle.setToggleState (n.followPitch, juce::dontSendNotification);
        stampMaxCopiesSlider.setValue (n.maxCopies, juce::dontSendNotification);
        updating = false;
        updateEnabled();
        repaint();
    }

    upic::stamp::StampSettings getStampSettings() const
    {
        upic::stamp::StampSettings s;
        s.spacingMode = spacingModeForItemId (stampSpacingModeBox.getSelectedId());
        if (s.spacingMode == upic::stamp::SpacingMode::GridSteps)
            s.spacingSteps = (int) std::lround (stampSpacingSlider.getValue());
        else
            s.spacingSeconds = stampSpacingSlider.getValue();
        // keep the inactive unit's last value, so switching modes back is stable
        s.spacingSeconds = stampSpacingModeBox.getSelectedId() == 2
                               ? stampSecondsValue : stampSpacingSlider.getValue();
        s.spacingSteps = stampSpacingModeBox.getSelectedId() == 2
                             ? (int) std::lround (stampSpacingSlider.getValue()) : stampStepsValue;
        s.followPitch = stampFollowPitchToggle.getToggleState();
        s.maxCopies = (int) std::lround (stampMaxCopiesSlider.getValue());
        return upic::stamp::normalise (s);
    }

    void setSnapToGeometry (bool on)
    {
        updating = true;
        snapToGeometryToggle.setToggleState (on, juce::dontSendNotification);
        updating = false;
        repaint();
    }

    bool getSnapToGeometry() const { return snapToGeometryToggle.getToggleState(); }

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
        // D7: sixteen rows now share the card; the tighter inline gap keeps
        // every existing row's size and the card's fixed rectangle.
        const int gap = upic::ui_metrics::inlineGap;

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
        placeRow (symmetryLab, symmetryBox);
        placeRow (axisToggleLab, axisToggle);
        placeRow (axisTimeLab, axisTimeSlider);
        placeRow (axisPitchLab, axisPitchSlider);
        placeRow (harmonicsLab, harmonicsEdit);
        placeRow (stampSpacingModeLab, stampSpacingModeBox);
        placeRow (stampSpacingLab, stampSpacingSlider);
        placeRow (stampFollowPitchLab, stampFollowPitchToggle);
        placeRow (stampMaxCopiesLab, stampMaxCopiesSlider);
        placeRow (snapToGeometryLab, snapToGeometryToggle);

        auto buttonRow = inner.removeFromBottom (upic::ui_metrics::overlayButtonRow);
        doneBtn.setBounds (buttonRow.removeFromRight (upic::ui_metrics::overlayOkButtonWidth));
        const int referenceWidth = upic::ui_metrics::overlayOkButtonWidth * 2;
        referenceBtn.setBounds (buttonRow.removeFromLeft (referenceWidth));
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
    std::function<void()> onReferenceLayers;

    juce::ComboBox kindBox, directionBox;
    juce::Slider cyclesSlider, phaseSlider, seedSlider, walkStepSlider;
    juce::ComboBox symmetryBox;
    juce::ToggleButton axisToggle;
    juce::Slider axisTimeSlider, axisPitchSlider;
    juce::TextEditor harmonicsEdit;
    juce::ComboBox stampSpacingModeBox;
    juce::Slider stampSpacingSlider, stampMaxCopiesSlider;
    juce::ToggleButton stampFollowPitchToggle;
    juce::ToggleButton snapToGeometryToggle;
    juce::TextButton doneBtn;
    juce::TextButton referenceBtn { "Reference layers" };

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

        const bool customAxis = axisToggle.getToggleState();
        axisTimeSlider.setEnabled (customAxis);
        axisPitchSlider.setEnabled (customAxis);
    }

    juce::Label kindLab, cyclesLab, phaseLab, seedLab, walkStepLab, directionLab;
    juce::Label symmetryLab, axisToggleLab, axisTimeLab, axisPitchLab, harmonicsLab;
    juce::Label stampSpacingModeLab, stampSpacingLab, stampFollowPitchLab, stampMaxCopiesLab;
    juce::Label snapToGeometryLab;
    double stampSecondsValue = 0.5;
    int stampStepsValue = 1;
    bool updating = false;

    void applyStampSpacingRange()
    {
        const bool steps = stampSpacingModeBox.getSelectedId() == 2;
        if (steps)
        {
            stampSpacingSlider.setRange (upic::stamp::kMinSpacingSteps,
                                         upic::stamp::kMaxSpacingSteps, 1.0);
            stampSpacingSlider.setNumDecimalPlacesToDisplay (0);
            stampSpacingSlider.setTextValueSuffix (" steps");
            stampSpacingSlider.setValue ((double) stampStepsValue, juce::dontSendNotification);
        }
        else
        {
            stampSpacingSlider.setRange (upic::stamp::kMinSpacingSeconds,
                                         upic::stamp::kMaxSpacingSeconds, 0.05);
            stampSpacingSlider.setNumDecimalPlacesToDisplay (2);
            stampSpacingSlider.setTextValueSuffix (" s");
            stampSpacingSlider.setValue (stampSecondsValue, juce::dontSendNotification);
        }
    }
};
