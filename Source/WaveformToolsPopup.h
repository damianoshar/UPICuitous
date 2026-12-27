#pragma once

//==============================================================================
// D16: the waveform editor's compact tools card.
//
// The wave editor's preset row keeps its eight buttons exactly as they are.
// The rest of the wave cycle's tools live here, in the same overlay-card
// grammar the drawing tools' options use (D2): a backdrop, a centred card, a
// tap on the backdrop (or Escape) dismisses it, and the controls wear the
// P2/P5/P6/P9/P10 tokens.
//
// The card holds:
//
//   - the shape row: Sine, Saw, Sqr, Tri and seeded Noise;
//   - the whole-wave commands: Normalize, Invert, Reverse, Remove DC and
//     Smooth;
//   - the additive partials editor: the count, the amplitudes and phases,
//     and Build, which rebuilds the cycle from the sum.
//
// The popup owns no document state. It tells the app which command to apply;
// the app runs it through the existing wave transaction, so every button is
// one undo step.
//==============================================================================

#include <JuceHeader.h>

#include <cmath>
#include <string>
#include <vector>

#include "CardTheme.h"
#include "ControlTheme.h"
#include "OverlayCard.h"
#include "SurfaceTheme.h"
#include "TextTheme.h"
#include "TypeTheme.h"
#include "UiMetrics.h"
#include "UpicButtonIcons.h"
#include "WaveformShapes.h"

struct WaveformToolsPopup : juce::Component
{
    static constexpr int titleH = 28;

    WaveformToolsPopup()
    {
        // P10: this shell is a card.
        upic::buttonIcons::declareSurfaceRole (*this,
            upic::ui_metrics::surface_roles::card);

        shapeButtons[0].setButtonText ("Sine");
        shapeButtons[1].setButtonText ("Saw");
        shapeButtons[2].setButtonText ("Sqr");
        shapeButtons[3].setButtonText ("Tri");
        shapeButtons[4].setButtonText ("Noise");
        static const char* const shapeNames[] = {
            "waveShapeSineBtn", "waveShapeSawBtn", "waveShapeSqrBtn",
            "waveShapeTriBtn", "waveShapeNoiseBtn" };
        static const char* const shapeTips[] = {
            "Make the wave a Sine shape",
            "Make the wave a Saw shape",
            "Make the wave a Square shape",
            "Make the wave a Triangle shape",
            "Make the wave seeded Noise (the seed sets the table)" };
        // U11: the captions are the narrow plate's words (Sqr, Tri); the whole
        // shape name goes to the accessible title, which is what a reader says.
        static const char* const shapeWords[] = {
            "Sine", "Sawtooth", "Square", "Triangle", "Noise" };
        static const upic::wave_shapes::Shape shapes[] = {
            upic::wave_shapes::Shape::Sine,
            upic::wave_shapes::Shape::Saw,
            upic::wave_shapes::Shape::Square,
            upic::wave_shapes::Shape::Triangle,
            upic::wave_shapes::Shape::Noise };

        for (int i = 0; i < 5; ++i)
        {
            auto& b = shapeButtons[i];
            b.setName (shapeNames[i]);
            b.setTooltip (shapeTips[i]);
            b.setTitle (shapeWords[i]);
            addAndMakeVisible (b);
            b.onClick = [this, i]
            {
                if (onShape == nullptr) return;
                const auto shape = shapes[i];
                const unsigned seed = shape == upic::wave_shapes::Shape::Noise
                                          ? (unsigned) std::lround (seedSlider.getValue())
                                          : upic::wave_shapes::kDefaultSeed;
                onShape (shape, seed);
            };
        }

        seedSlider.setName ("waveSeedSlider");
        seedSlider.setSliderStyle (juce::Slider::LinearHorizontal);
        seedSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 64, 20);
        seedSlider.setNumDecimalPlacesToDisplay (0);
        seedSlider.setRange (1.0, 1000000000.0, 1.0);
        seedSlider.setValue ((double) upic::wave_shapes::kDefaultSeed,
                             juce::dontSendNotification);
        seedSlider.setTooltip ("The noise seed: the same seed makes the same noise.");
        addAndMakeVisible (seedSlider);

        static const char* const wholeNames[] = {
            "waveWholeInvertBtn", "waveWholeReverseBtn", "waveWholeDcBtn",
            "waveWholeNormalizeBtn", "waveWholeSmoothBtn" };
        static const char* const wholeTips[] = {
            "Invert the wave's samples",
            "Reverse the wave's cycle",
            "Remove the wave's DC offset",
            "Scale the wave to full scale (silence stays silent)",
            "Smooth the wave with three wrap-around passes" };
        static upic::wave_shapes::WholeWave wholeOps[] = {
            upic::wave_shapes::WholeWave::Invert,
            upic::wave_shapes::WholeWave::Reverse,
            upic::wave_shapes::WholeWave::RemoveDc,
            upic::wave_shapes::WholeWave::Normalize,
            upic::wave_shapes::WholeWave::Smooth };

        for (int i = 0; i < 5; ++i)
        {
            auto& b = wholeButtons[i];
            b.setName (wholeNames[i]);
            b.setButtonText (upic::wave_shapes::wholeWaveName (wholeOps[i]));
            b.setTooltip (wholeTips[i]);
            addAndMakeVisible (b);
            b.onClick = [this, op = wholeOps[i]]
            {
                if (onWholeWave != nullptr) onWholeWave (op);
            };
        }
        // The fifth command says what it does: the preset row's Smooth is
        // three passes, and so is this one.
        wholeButtons[4].setButtonText ("Smooth x3");

        countSlider.setName ("wavePartialsCountSlider");
        countSlider.setSliderStyle (juce::Slider::LinearHorizontal);
        countSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 52, 20);
        countSlider.setNumDecimalPlacesToDisplay (0);
        countSlider.setRange (1.0, 16.0, 1.0);
        countSlider.setValue (3.0, juce::dontSendNotification);
        countSlider.setTooltip ("How many harmonics the additive sum uses (1-16).");
        addAndMakeVisible (countSlider);

        setEditor (ampsEdit, "wavePartialsAmpsEdit",
                   "The harmonics' amplitudes, comma-separated (1, 0.5, 0.25).",
                   "1, 0.5, 0.25", "1, 0.5, 0.25");
        setEditor (phasesEdit, "wavePartialsPhasesEdit",
                   "The harmonics' phases in turns, comma-separated (0, 0.25).",
                   "0, 0, 0", "0, 0.25");

        buildBtn.setName ("wavePartialsBuildBtn");
        buildBtn.setButtonText ("Build cycle from partials");
        buildBtn.setTooltip ("Rebuild the cycle from the partials.");
        buildBtn.onClick = [this]
        {
            if (onBuildPartials == nullptr) return;
            const int count = (int) std::lround (countSlider.getValue());
            onBuildPartials (count,
                             upic::wave_shapes::parseValues (ampsEdit.getText().toStdString()),
                             upic::wave_shapes::parseValues (phasesEdit.getText().toStdString()));
        };
        addAndMakeVisible (buildBtn);

        doneBtn.setName ("waveToolsDoneBtn");
        doneBtn.setButtonText ("Done");
        upic::buttonIcons::declareRole (doneBtn,
            upic::ui_metrics::control_roles::primaryAction);
        doneBtn.onClick = [this]
        {
            if (onDismiss != nullptr) onDismiss();
        };
        addAndMakeVisible (doneBtn);

        addRow (shapeLab, "Shape");
        addRow (seedLab, "Seed");
        addRow (wholeLab, "Whole wave");
        addRow (partialsLab, "Partials");
        addRow (ampsLab, "Amplitudes");
        addRow (phasesLab, "Phases");
        addLabel (wholeLab2, "");
        addLabel (buildLab, "");
    }

    /** The card's rectangle inside the window. */
    juce::Rectangle<int> cardRect() const
    {
        const auto r = upic::overlay_card::cardFor (upic::overlay_card::Shell::WaveTools,
                                                    getWidth(), getHeight());
        return juce::Rectangle<int> (r.x, r.y, r.w, r.h);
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
        g.drawText ("Waveform tools", card.reduced (12, 0).removeFromTop (titleH),
                    juce::Justification::centredLeft);
    }

    void resized() override
    {
        auto inner = cardRect().reduced (upic::overlay_card::kPaddingX,
                                         upic::overlay_card::kPaddingY);
        inner.removeFromTop (titleH);

        const int labelW = upic::ui_metrics::labelColumnWide;
        const int rowH = upic::ui_metrics::controlRow;
        const int gap = upic::ui_metrics::inlineGap;

        auto placeRow = [&inner, labelW, rowH, gap] (juce::Label& label,
                                                     juce::Component& control)
        {
            auto row = inner.removeFromTop (rowH);
            label.setBounds (row.removeFromLeft (labelW));
            control.setBounds (row);
            inner.removeFromTop (gap);
        };

        // the shape row: five equal cells beside the label
        {
            auto row = inner.removeFromTop (rowH);
            shapeLab.setBounds (row.removeFromLeft (labelW));
            const int each = (row.getWidth() - gap * 4) / 5;
            for (auto& b : shapeButtons)
            {
                b.setBounds (row.removeFromLeft (juce::jmax (1, each)));
                row.removeFromLeft (gap);
            }
            inner.removeFromTop (gap);
        }

        placeRow (seedLab, seedSlider);

        // the whole-wave commands: a three-cell grid, two rows
        auto placeWholeRow = [&inner, labelW, rowH, gap] (juce::Label& label,
                                                          juce::TextButton& first,
                                                          juce::TextButton& second,
                                                          juce::TextButton* third)
        {
            auto row = inner.removeFromTop (rowH);
            label.setBounds (row.removeFromLeft (labelW));
            const int each = (row.getWidth() - gap * 2) / 3;
            first.setBounds (row.removeFromLeft (juce::jmax (1, each)));
            row.removeFromLeft (gap);
            second.setBounds (row.removeFromLeft (juce::jmax (1, each)));
            row.removeFromLeft (gap);
            if (third != nullptr)
                third->setBounds (row.removeFromLeft (juce::jmax (1, each)));
            inner.removeFromTop (gap);
        };
        placeWholeRow (wholeLab, wholeButtons[0], wholeButtons[1], &wholeButtons[2]);
        placeWholeRow (wholeLab2, wholeButtons[3], wholeButtons[4], nullptr);

        placeRow (partialsLab, countSlider);
        placeRow (ampsLab, ampsEdit);
        placeRow (phasesLab, phasesEdit);

        // Build spans the control area under the partial fields.
        {
            auto row = inner.removeFromTop (rowH);
            buildLab.setBounds (row.removeFromLeft (labelW));
            buildBtn.setBounds (row);
            inner.removeFromTop (gap);
        }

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
    std::function<void (upic::wave_shapes::Shape, unsigned)> onShape;
    std::function<void (upic::wave_shapes::WholeWave)> onWholeWave;
    std::function<void (int, std::vector<float>, std::vector<float>)> onBuildPartials;

    juce::TextButton shapeButtons[5];
    juce::Slider seedSlider;
    juce::TextButton wholeButtons[5];
    juce::Slider countSlider;
    juce::TextEditor ampsEdit, phasesEdit;
    juce::TextButton buildBtn, doneBtn;

private:
    void setEditor (juce::TextEditor& edit, const char* name,
                    const char* tooltip, const char* emptyText,
                    const char* initialText)
    {
        edit.setName (name);
        edit.setTooltip (tooltip);
        edit.setMultiLine (false);
        edit.setReturnKeyStartsNewLine (false);
        edit.setTextToShowWhenEmpty (emptyText,
            juce::Colour (upic::text_theme::look().placeholder));
        edit.setText (initialText, false);
        edit.setFont (upic::type_theme::font (upic::type_theme::look().body));
        const auto& ed = upic::control_theme::look().editor;
        edit.setColour (juce::TextEditor::backgroundColourId,
                        juce::Colour (ed.background));
        edit.setColour (juce::TextEditor::textColourId,
                        juce::Colour (ed.text));
        edit.setColour (juce::TextEditor::outlineColourId,
                        juce::Colour (ed.outline));
        edit.setColour (juce::TextEditor::highlightColourId,
                        juce::Colour (ed.highlight));
        addAndMakeVisible (edit);
    }

    void addRow (juce::Label& label, const char* text)
    {
        addLabel (label, text);
    }

    void addLabel (juce::Label& label, const char* text)
    {
        addAndMakeVisible (label);
        label.setText (text, juce::dontSendNotification);
        label.setJustificationType (juce::Justification::centredRight);
        label.setFont (upic::type_theme::font (upic::type_theme::look().section));
        label.setColour (juce::Label::textColourId,
                         juce::Colour (upic::text_theme::look().strong));
    }

    juce::Label shapeLab, seedLab, wholeLab, wholeLab2, partialsLab,
                ampsLab, phasesLab, buildLab;
};
