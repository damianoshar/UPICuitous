#pragma once

//==============================================================================
// D17: the envelope editor's compact tools card.
//
// The envelope editor keeps its header buttons (+ and -) and the preset row
// (Flat, Percussive, Swell, Gate, Strings) exactly as they are. The rest of
// the curve's tools live here, in the same overlay-card grammar as the
// drawing tools' options (D2) and the wave editor's tools (D16): a backdrop,
// a centred card, and a tap on the backdrop (or Escape) dismisses it.
//
// The card holds:
//
//   - the generators: Decay (exponential 1 -> 0), Ramp (linear 1 -> 0) and
//     Swell (exponential 0 -> 1), drawn at the card's rate;
//   - the decay fit: Fit decay rewrites the curve's interior onto the
//     exponential between its own ends;
//   - the whole-curve commands: Smooth and Normalize;
//   - the mirrors: Mirror time (the curve plays backwards) and Mirror amp
//     (the curve turns over);
//   - the scale: a time factor and an amplitude factor, applied together.
//
// The popup owns no document state. It tells the app which command to apply;
// the app runs it through the existing envelope transaction, so every button
// is one undo step.
//==============================================================================

#include <JuceHeader.h>

#include <cmath>
#include <vector>

#include "CardTheme.h"
#include "ControlTheme.h"
#include "OverlayCard.h"
#include "SurfaceTheme.h"
#include "TextTheme.h"
#include "TypeTheme.h"
#include "UiMetrics.h"
#include "UpicButtonIcons.h"
#include "EnvelopeShapes.h"

struct EnvelopeToolsPopup : juce::Component
{
    static constexpr int titleH = 28;

    EnvelopeToolsPopup()
    {
        // P10: this shell is a card.
        upic::buttonIcons::declareSurfaceRole (*this,
            upic::ui_metrics::surface_roles::card);

        static const char* const genNames[] = {
            "envGenDecayBtn", "envGenRampBtn", "envGenSwellBtn" };
        static const char* const genTips[] = {
            "Generate an exponential decay from full gain to silence",
            "Generate a straight ramp from full gain to silence",
            "Generate an exponential swell from silence to full gain" };
        static const upic::env_shapes::Generator generators[] = {
            upic::env_shapes::Generator::Decay,
            upic::env_shapes::Generator::Ramp,
            upic::env_shapes::Generator::Swell };

        for (int i = 0; i < 3; ++i)
        {
            auto& b = genButtons[i];
            b.setName (genNames[i]);
            b.setButtonText (upic::env_shapes::generatorName (generators[i]));
            b.setTooltip (genTips[i]);
            addAndMakeVisible (b);
            b.onClick = [this, i]
            {
                if (onGenerate == nullptr) return;
                onGenerate (generators[i], (float) rateSlider.getValue());
            };
        }

        rateSlider.setName ("envRateSlider");
        rateSlider.setSliderStyle (juce::Slider::LinearHorizontal);
        rateSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 56, 20);
        rateSlider.setNumDecimalPlacesToDisplay (1);
        rateSlider.setRange (0.0, 16.0, 0.5);
        rateSlider.setValue (4.0, juce::dontSendNotification);
        rateSlider.setTooltip ("The decay curve's rate: 0 is a straight line.");
        addAndMakeVisible (rateSlider);

        fitBtn.setName ("envFitDecayBtn");
        fitBtn.setButtonText ("Fit decay");
        fitBtn.setTooltip ("Reshape the curve between its own ends onto the decay curve.");
        fitBtn.onClick = [this]
        {
            if (onFitDecay != nullptr) onFitDecay ((float) rateSlider.getValue());
        };
        addAndMakeVisible (fitBtn);

        smoothBtn.setName ("envSmoothBtn");
        smoothBtn.setButtonText ("Smooth");
        smoothBtn.setTooltip ("Average each point with its neighbours; the ends stay put.");
        smoothBtn.onClick = [this] { if (onSmooth != nullptr) onSmooth(); };
        addAndMakeVisible (smoothBtn);

        normBtn.setName ("envNormalizeBtn");
        normBtn.setButtonText ("Normalize");
        normBtn.setTooltip ("Scale the curve so its peak is full gain; silence stays silent.");
        normBtn.onClick = [this] { if (onNormalize != nullptr) onNormalize(); };
        addAndMakeVisible (normBtn);

        mirrorTimeBtn.setName ("envMirrorTimeBtn");
        mirrorTimeBtn.setButtonText ("Mirror time");
        mirrorTimeBtn.setTooltip ("Play the curve backwards.");
        mirrorTimeBtn.onClick = [this] { if (onMirrorTime != nullptr) onMirrorTime(); };
        addAndMakeVisible (mirrorTimeBtn);

        mirrorAmpBtn.setName ("envMirrorAmpBtn");
        mirrorAmpBtn.setButtonText ("Mirror amp");
        mirrorAmpBtn.setTooltip ("Turn the curve over: a decay becomes a swell.");
        mirrorAmpBtn.onClick = [this] { if (onMirrorAmp != nullptr) onMirrorAmp(); };
        addAndMakeVisible (mirrorAmpBtn);

        scaleTimeSlider.setName ("envScaleTimeSlider");
        scaleTimeSlider.setSliderStyle (juce::Slider::LinearHorizontal);
        scaleTimeSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 56, 20);
        scaleTimeSlider.setNumDecimalPlacesToDisplay (2);
        scaleTimeSlider.setRange (0.25, 4.0, 0.05);
        scaleTimeSlider.setValue (1.0, juce::dontSendNotification);
        scaleTimeSlider.setTooltip ("Scale the curve in time about its start.");
        addAndMakeVisible (scaleTimeSlider);

        scaleAmpSlider.setName ("envScaleAmpSlider");
        scaleAmpSlider.setSliderStyle (juce::Slider::LinearHorizontal);
        scaleAmpSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 56, 20);
        scaleAmpSlider.setNumDecimalPlacesToDisplay (2);
        scaleAmpSlider.setRange (0.25, 4.0, 0.05);
        scaleAmpSlider.setValue (1.0, juce::dontSendNotification);
        scaleAmpSlider.setTooltip ("Scale the curve's gain; full gain is the ceiling.");
        addAndMakeVisible (scaleAmpSlider);

        applyScaleBtn.setName ("envApplyScaleBtn");
        applyScaleBtn.setButtonText ("Apply scale");
        applyScaleBtn.setTooltip ("Apply the time and amplitude factors together.");
        applyScaleBtn.onClick = [this]
        {
            if (onScale != nullptr)
                onScale ((float) scaleTimeSlider.getValue(),
                         (float) scaleAmpSlider.getValue());
        };
        addAndMakeVisible (applyScaleBtn);

        doneBtn.setName ("envToolsDoneBtn");
        doneBtn.setButtonText ("Done");
        upic::buttonIcons::declareRole (doneBtn,
            upic::ui_metrics::control_roles::primaryAction);
        doneBtn.onClick = [this]
        {
            if (onDismiss != nullptr) onDismiss();
        };
        addAndMakeVisible (doneBtn);

        addLabel (genLab, "Generate");
        addLabel (rateLab, "Curve");
        addLabel (shapeLab, "Shape");
        addLabel (mirrorLab, "Mirror");
        addLabel (scaleTimeLab, "Scale time");
        addLabel (scaleAmpLab, "Scale amp");
        addLabel (applyLab, "");
    }

    /** The card's rectangle inside the window. */
    juce::Rectangle<int> cardRect() const
    {
        const auto r = upic::overlay_card::cardFor (upic::overlay_card::Shell::EnvTools,
                                                    getWidth(), getHeight());
        return juce::Rectangle<int> (r.x, r.y, r.w, r.h);
    }

    void paint (juce::Graphics& g) override
    {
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
        g.drawText ("Envelope tools", card.reduced (12, 0).removeFromTop (titleH),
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

        // a row of equal cells beside the label
        auto placeCells = [&inner, labelW, rowH, gap] (juce::Label& label,
                                                       juce::TextButton** cells,
                                                       int count)
        {
            auto row = inner.removeFromTop (rowH);
            label.setBounds (row.removeFromLeft (labelW));
            const int each = (row.getWidth() - gap * (count - 1)) / count;
            for (int i = 0; i < count; ++i)
            {
                cells[i]->setBounds (row.removeFromLeft (juce::jmax (1, each)));
                row.removeFromLeft (gap);
            }
            inner.removeFromTop (gap);
        };

        juce::TextButton* gen[] = { &genButtons[0], &genButtons[1], &genButtons[2] };
        placeCells (genLab, gen, 3);
        placeRow (rateLab, rateSlider);

        juce::TextButton* shape[] = { &fitBtn, &smoothBtn, &normBtn };
        placeCells (shapeLab, shape, 3);

        juce::TextButton* mirror[] = { &mirrorTimeBtn, &mirrorAmpBtn };
        placeCells (mirrorLab, mirror, 2);

        placeRow (scaleTimeLab, scaleTimeSlider);
        placeRow (scaleAmpLab, scaleAmpSlider);

        // Apply scale spans the control area under its two factors.
        {
            auto row = inner.removeFromTop (rowH);
            applyLab.setBounds (row.removeFromLeft (labelW));
            applyScaleBtn.setBounds (row);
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
    std::function<void (upic::env_shapes::Generator, float)> onGenerate;
    std::function<void (float)> onFitDecay;
    std::function<void()> onSmooth;
    std::function<void()> onNormalize;
    std::function<void()> onMirrorTime;
    std::function<void()> onMirrorAmp;
    std::function<void (float, float)> onScale;

    juce::TextButton genButtons[3];
    juce::Slider rateSlider;
    juce::TextButton fitBtn, smoothBtn, normBtn;
    juce::TextButton mirrorTimeBtn, mirrorAmpBtn;
    juce::Slider scaleTimeSlider, scaleAmpSlider;
    juce::TextButton applyScaleBtn, doneBtn;

private:
    void addLabel (juce::Label& label, const char* text)
    {
        addAndMakeVisible (label);
        label.setText (text, juce::dontSendNotification);
        label.setJustificationType (juce::Justification::centredRight);
        label.setFont (upic::type_theme::font (upic::type_theme::look().section));
        label.setColour (juce::Label::textColourId,
                         juce::Colour (upic::text_theme::look().strong));
    }

    juce::Label genLab, rateLab, shapeLab, mirrorLab, scaleTimeLab,
                scaleAmpLab, applyLab;
};
