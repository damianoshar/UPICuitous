#pragma once

//==============================================================================
// R5.22 (the review's R055): the app's look and feel.
//
// The app's LookAndFeel used to be nested inside MainComponent: the window's
// shell carried the app's widget styling with it - the fonts, the button
// icons, the status line and the knob's fallback track. Nothing outside the
// shell could name the class, and the shell could not be read without the
// window.
//
// R5.22 moves it out: the class is the app's look and feel, at the app's
// namespace, in a file of its own. It is still the window's look and feel -
// MainComponent installs it - but it is no longer the window's own business.
//
// It holds no widget and no document, and it knows only two things about the
// app: the button icons (Source/UpicButtonIcons.h) and the knob's fallback
// track (Source/Knob.h).
//
// The theme registry (Source/ThemeRegistry.h) owns the colours; this class
// owns the widgets' behaviour - what is painted, and how.
//==============================================================================

#include <JuceHeader.h>
#include "Knob.h"
#include "TypeTheme.h"   // R5.26: the app's typography, at an edge of its own
#include "UpicButtonIcons.h"

namespace upic
{
    // v1.33.3: the toolbar's fonts follow the layout's scale factor. The
    // LookAndFeel_V4 derives a button's font from its HEIGHT, which the
    // shrink-to-fit capped - so a small window made the text wrap or clip.
    // Here the fonts scale with the layout, so a control's text is always
    // whole, and the layout can measure the text it needs.
    class UpicLookAndFeel : public juce::LookAndFeel_V4
    {
    public:
        float uiScale = 1.0f;

        // The buttons' and the toggles' type is the app's, scaled with the
        // layout; the clamps around it are the look and feel's own.
        juce::Font buttonFont() const
        {
            const auto& step = upic::type_theme::look().button;
            return withDefaultMetrics (upic::type_theme::options (
                { juce::jlimit (8.0f, step.size, step.size * uiScale), step.bold }));
        }
        juce::Font toggleFont() const
        {
            const auto& step = upic::type_theme::look().control;
            return withDefaultMetrics (upic::type_theme::options (
                { juce::jlimit (8.0f, step.size, step.size * uiScale), step.bold }));
        }

        juce::Font getTextButtonFont (juce::TextButton&, int) override { return buttonFont(); }
        // Paint icons as an addition to the ORIGINAL visible label, never as
        // a replacement. On short buttons use icon+text; on narrow buttons
        // stack a small symbol above the text. When a control is too small
        // for both, the original JUCE text takes priority over the icon.
        void drawButtonText (juce::Graphics& g, juce::TextButton& button,
                             bool highlighted, bool down) override
        {
            const auto* icon = upic::buttonIcons::drawableFor (button);
            if (icon == nullptr)
            {
                if (upic::buttonIcons::singleLineText (button))
                {
                    const auto font = buttonFont();
                    g.setFont (font);
                    g.setColour (button.findColour (button.getToggleState()
                        ? juce::TextButton::textColourOnId : juce::TextButton::textColourOffId));
                    if (! button.isEnabled()) g.setOpacity (0.5f);
                    g.drawFittedText (button.getButtonText(),
                                      button.getLocalBounds().reduced (3, 0),
                                      juce::Justification::centred, 1, 0.55f);
                    return;
                }
                juce::LookAndFeel_V4::drawButtonText (g, button, highlighted, down);
                return;
            }

            const auto bounds = button.getLocalBounds();
            const auto label = button.getButtonText();
            const auto font = buttonFont();
            if (label.isEmpty())
            {
                const float sz = (float) juce::jmin (18, juce::jmin (bounds.getWidth(), bounds.getHeight()) - 4);
                if (sz > 0.0f)
                    icon->drawWithin (g, { ((float) bounds.getWidth() - sz) * 0.5f,
                                            ((float) bounds.getHeight() - sz) * 0.5f, sz, sz },
                                      juce::RectanglePlacement::centred,
                                      button.isEnabled() ? 1.0f : 0.42f);
                return;
            }

            const auto drawLabel = [&] (juce::Rectangle<int> labelBounds, juce::Font labelFont)
            {
                g.setFont (labelFont);
                g.setColour (button.findColour (button.getToggleState()
                    ? juce::TextButton::textColourOnId : juce::TextButton::textColourOffId));
                if (! button.isEnabled()) g.setOpacity (0.5f);
                g.drawFittedText (label, labelBounds, juce::Justification::centred, 1, 0.55f);
            };

            // Prefer horizontal icons when the text fits without shrinking.
            // The estimate errs on the generous side for the variable-width
            // UI font, avoiding unreadable icons+labels in narrow controls.
            const int sideIconSize = juce::jmax (0, juce::jmin (juce::jlimit (10, 17,
                                             juce::roundToInt (16.0f * uiScale)), bounds.getHeight() - 6));
            const int estimatedLabelWidth = juce::roundToInt (
                font.getHeight() * 0.58f * (float) label.length());
            const bool compactPreset = upic::buttonIcons::compactShapeButton (button);
            const bool forceInline = upic::buttonIcons::inlineIcon (button);
            const bool sideBySide = forceInline
                || (! compactPreset
                    && bounds.getWidth() >= estimatedLabelWidth + sideIconSize + 12);

            // P1: the narrow Exit is the icon-only fallback; its caption
            // stays on the button for the tooltip and the accessibility
            // layer, but the 32 dp cell shows only the cross.
            if (! sideBySide && label == "Exit")
            {
                const float sz = (float) juce::jmax (0, juce::jmin (bounds.getWidth(),
                                                                    bounds.getHeight()) - 4);
                if (sz > 0.0f)
                    icon->drawWithin (g, { ((float) bounds.getWidth() - sz) * 0.5f,
                                            ((float) bounds.getHeight() - sz) * 0.5f,
                                            sz, sz },
                                      juce::RectanglePlacement::centred,
                                      button.isEnabled() ? 1.0f : 0.42f);
                return;
            }

            if (sideBySide && sideIconSize > 0)
            {
                // v1.34.4: the wave and env window's buttons centre the
                // icon+caption block - the icon sits right before the text.
                int iconX = 4;
                juce::Rectangle<int> textArea;
                if (forceInline)
                {
                    const int textW = juce::GlyphArrangement::getStringWidthInt (font, label);
                    const int blockW = juce::jmin (bounds.getWidth() - 4,
                                                  sideIconSize + 3 + textW);
                    iconX = (bounds.getWidth() - blockW) / 2;
                    textArea = juce::Rectangle<int> (iconX + sideIconSize + 3, bounds.getY(),
                                                     juce::jmax (1, blockW - sideIconSize - 3),
                                                     bounds.getHeight());
                }
                else
                {
                    textArea = bounds.withTrimmedLeft (iconX + sideIconSize + 3)
                                       .withTrimmedRight (2);
                }
                const int iconY = (bounds.getHeight() - sideIconSize) / 2;
                icon->drawWithin (g, { (float) iconX, (float) iconY,
                                       (float) sideIconSize, (float) sideIconSize },
                                  juce::RectanglePlacement::centred,
                                  button.isEnabled() ? 1.0f : 0.42f);
                drawLabel (textArea, font);
                return;
            }

            // The waveform/envelope preset row is about 26px high. Even
            // there, show BOTH the miniature actual shape and its original
            // caption (Sine, Saw, Sqr, Tri, Noise, Smooth, Norm, etc.).
            if (bounds.getHeight() >= 19 && bounds.getWidth() >= 16)
            {
                const int topPadding = 1;
                const int iconSize = juce::jlimit (7, 12, (bounds.getHeight() - 4) / 2);
                icon->drawWithin (g, { (float) (bounds.getWidth() - iconSize) * 0.5f,
                                       (float) topPadding, (float) iconSize, (float) iconSize },
                                  juce::RectanglePlacement::centred,
                                  button.isEnabled() ? 1.0f : 0.42f);
                const int labelTop = topPadding + iconSize + 1;
                const auto smallFont = font.withHeight (juce::jlimit (7.0f, 10.0f,
                    (float) (bounds.getHeight() - labelTop) * 0.94f));
                drawLabel (bounds.withTrimmedTop (labelTop).reduced (1, 0), smallFont);
                return;
            }

            // Very small controls retain the readable original text rather
            // than silently becoming pictogram-only buttons. v1.34.3: the
            // caption stays on one line where the user asked for it (the
            // zoom Reset is the visible case) - JUCE's default wraps to 2.
            if (upic::buttonIcons::singleLineText (button))
            {
                drawLabel (button.getLocalBounds().reduced (3, 0), font);
                return;
            }
            juce::LookAndFeel_V4::drawButtonText (g, button, highlighted, down);
        }

        void drawComboBox (juce::Graphics& g, int width, int height,
                           bool isButtonDown, int buttonX, int buttonY,
                           int buttonW, int buttonH, juce::ComboBox& box) override
        {
            juce::LookAndFeel_V4::drawComboBox (g, width, height, isButtonDown,
                                                buttonX, buttonY, buttonW, buttonH, box);
            if (const auto* icon = upic::buttonIcons::toolDrawable (box))
            {
                const float sz = (float) juce::jlimit (10, 17, height - 8);
                icon->drawWithin (g, { 6.0f, (height - sz) * 0.5f, sz, sz },
                                  juce::RectanglePlacement::centred, box.isEnabled() ? 1.0f : 0.4f);
            }
        }

        void positionComboBoxText (juce::ComboBox& box, juce::Label& label) override
        {
            juce::LookAndFeel_V4::positionComboBoxText (box, label);
            if (box.getName() == "toolBox")
                label.setBounds (label.getBounds().withTrimmedLeft (20));
        }
        juce::Font getComboBoxFont (juce::ComboBox&) override { return buttonFont(); }
        juce::Font getLabelFont (juce::Label& l) override
        { return withDefaultMetrics (juce::FontOptions (l.getFont().getHeight() * uiScale)); }

        // v1.34.5: the status line stays on one line. Label's default draw
        // wraps to a second line whenever the label happens to be tall
        // enough, which the shrink-to-fit layout can produce; the status
        // card is measured to that single line instead.
        void drawLabel (juce::Graphics& g, juce::Label& label) override
        {
            if (label.getName() != "statusLab")
            {
                juce::LookAndFeel_V4::drawLabel (g, label);
                return;
            }

            g.fillAll (label.findColour (juce::Label::backgroundColourId));
            if (label.isBeingEdited())
            {
                juce::LookAndFeel_V4::drawLabel (g, label);
                return;
            }

            const auto alpha = label.isEnabled() ? 1.0f : 0.5f;
            const juce::Font font (getLabelFont (label));
            g.setColour (label.findColour (juce::Label::textColourId)
                              .withMultipliedAlpha (alpha));
            g.setFont (font);
            const auto textArea = getLabelBorderSize (label)
                                      .subtractedFrom (label.getLocalBounds());
            g.drawFittedText (label.getText(), textArea,
                              label.getJustificationType(), 1, 0.55f);
        }

        // F11: the knob's horizontal fallback draws its own track and its
        // own value text, so the slider's area is the track's area - the
        // drag and the drawing then agree.
        juce::Slider::SliderLayout getSliderLayout (juce::Slider& slider) override
        {
            if (auto* knob = dynamic_cast<upic::Knob*> (&slider))
                if (knob->isFallback())
                {
                    juce::Slider::SliderLayout layout;
                    layout.sliderBounds = knob->fallbackTrackArea()
                                              .reduced (upic::Knob::kTrackInset, 0);
                    layout.textBoxBounds = {};
                    return layout;
                }

            return juce::LookAndFeel_V4::getSliderLayout (slider);
        }

        // the V4 default, but with the app's scale: the toggle's text then
        // never has to wrap onto a second line
        void drawToggleButton (juce::Graphics& g, juce::ToggleButton& button,
                               bool highlighted, bool down) override
        {
            const auto font = toggleFont();
            const auto fontSize = font.getHeight();
            const auto tickWidth = fontSize * 1.1f;
            const auto* icon = upic::buttonIcons::drawableFor (button);
            if (icon != nullptr && button.getWidth() >= 34)
            {
                const float sz = juce::jlimit (10.0f, 18.0f, fontSize * 1.04f);
                const float top = ((float) button.getHeight() - sz) * 0.5f;
                const auto accent = button.findColour (juce::ToggleButton::tickColourId);
                // The coloured icon plate is an explicit indicator of the
                // toggle's on/off state, replacing the default tick box.
                g.setColour (accent.withAlpha (button.getToggleState() ? 0.37f : 0.10f));
                g.fillRoundedRectangle ({ 2.0f, top - 2.0f, sz + 5.0f, sz + 4.0f }, 3.0f);
                if (button.getToggleState())
                {
                    g.setColour (accent.withAlpha (0.9f));
                    g.drawRoundedRectangle ({ 2.0f, top - 2.0f, sz + 5.0f, sz + 4.0f }, 3.0f, 1.1f);
                }
                icon->drawWithin (g, { 4.0f, top, sz, sz },
                                  juce::RectanglePlacement::centred,
                                  button.isEnabled() ? 1.0f : 0.42f);
                g.setColour (button.findColour (juce::ToggleButton::textColourId));
                g.setFont (font);
                if (! button.isEnabled()) g.setOpacity (0.5f);
                g.drawFittedText (button.getButtonText(),
                                  button.getLocalBounds().withTrimmedLeft ((int) sz + 11)
                                         .withTrimmedRight (2),
                                  juce::Justification::centredLeft, 1);
                return;
            }
            drawTickBox (g, button, 4.0f, ((float) button.getHeight() - tickWidth) * 0.5f,
                         tickWidth, tickWidth, button.getToggleState(), button.isEnabled(),
                         highlighted, down);
            g.setColour (button.findColour (juce::ToggleButton::textColourId));
            g.setFont (font);
            if (! button.isEnabled()) g.setOpacity (0.5f);
            g.drawFittedText (button.getButtonText(),
                              button.getLocalBounds()
                                     .withTrimmedLeft (juce::roundToInt (tickWidth) + 10)
                                     .withTrimmedRight (2),
                              juce::Justification::centredLeft, 10);
        }
    };
}
