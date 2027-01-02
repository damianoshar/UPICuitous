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

#include "ExactValue.h"
#include <JuceHeader.h>
#include "Knob.h"
#include "TypeTheme.h"   // R5.26: the app's typography, at an edge of its own
#include "UiMetrics.h"   // P3: the width roles the layout and the paint share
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

        // --- P6: the type step -----------------------------------------------
        // A row's interactive controls wear ONE type step. The step is the
        // interactive one - the theme's 15 - unless the row holds a primary
        // action, and then the whole row wears the primary step (16). The
        // control says which step its row wears; the caption never does.

        /** The font of the interactive step: the one every control in an
            ordinary row wears.
        */
        juce::Font interactiveFont() const
        {
            const auto& step = upic::type_theme::look().interactive;
            return withDefaultMetrics (upic::type_theme::options (
                upic::type_theme::scaled (
                    step, juce::jlimit (8.0f, step.size, step.size * uiScale))));
        }

        /** The font of the primary step: the row that holds a primary
            action wears it, so the action reads as the important one.
        */
        juce::Font primaryFont() const
        {
            const auto& step = upic::type_theme::look().primary;
            return withDefaultMetrics (upic::type_theme::options (
                upic::type_theme::scaled (
                    step, juce::jlimit (8.0f, step.size, step.size * uiScale))));
        }

        /** True when the control's row wears the primary type step. */
        static bool usesPrimaryStep (const juce::Component* c)
        {
            return c != nullptr
                && upic::buttonIcons::declaredTypeStep (*c)
                     == upic::ui_metrics::type_steps::primary;
        }

        /** The font a control wears: the interactive step, or the primary
            step when the control's row wears it.
        */
        juce::Font buttonFont (const juce::Component* c = nullptr) const
        {
            return usesPrimaryStep (c) ? primaryFont() : interactiveFont();
        }
        juce::Font toggleFont (const juce::Component* c = nullptr) const
        {
            return usesPrimaryStep (c) ? primaryFont() : interactiveFont();
        }

        juce::Font getTextButtonFont (juce::TextButton& b, int) override
        { return buttonFont (&b); }

        /** The fonts in DESIGN units: the layout's scale multiplies them
            when a control is placed. The measurement below is the same
            formula the layout uses, so a control's room and its caption
            cannot disagree - whichever side asks.
        */
        juce::Font designButtonFont (const juce::Component* c = nullptr) const
        {
            const auto& step = usesPrimaryStep (c) ? upic::type_theme::look().primary
                                                   : upic::type_theme::look().interactive;
            return withDefaultMetrics (upic::type_theme::options (step));
        }

        juce::Font designToggleFont (const juce::Component* c = nullptr) const
        {
            return designButtonFont (c);
        }

        // --- P3: the width roles -------------------------------------------
        // The layout measures a control with these terms and the painting
        // below uses the same ones, so the two cannot drift: the caption
        // that is measured is the caption that is drawn.

        /** The width of a toggle's indicator: the room the control's OWN
            role's indicator takes (P6). The role says which indicator it
            is - the tick box, the icon plate, the disclosure's chevron or
            the mixer's letter plate - and the caption never does. The icon
            plate is never narrower than the tick box, so the measurement
            and the paint cannot disagree about the room the caption gets.
        */
        int toggleIndicatorWidth (const juce::Component& c,
                                  const juce::Font& font) const
        {
            namespace ind = upic::ui_metrics::indicator_roles;
            switch (upic::buttonIcons::indicatorFor (c))
            {
                case upic::buttonIcons::ToggleIndicator::iconPlate:
                    return juce::jmax (indicatorSize (ind::tickBox, font),
                                       indicatorSize (ind::iconPlate, font));
                case upic::buttonIcons::ToggleIndicator::disclosure:
                    return indicatorSize (ind::chevron, font);
                case upic::buttonIcons::ToggleIndicator::letterPlate:
                    return indicatorSize (ind::letterPlate, font);
                case upic::buttonIcons::ToggleIndicator::tickBox:
                default:
                    return indicatorSize (ind::tickBox, font);
            }
        }

        /** An indicator's own size in pixels: the role's design size
            scaled with the type. The layout's scale multiplies the font,
            and the indicator follows the font, so the measurement (in
            design units) and the paint (at the layout's scale) agree.
        */
        static int indicatorSize (int designDp, const juce::Font& font)
        {
            const float design = upic::type_theme::look().interactive.size;
            if (design <= 0.0f) return designDp;
            return juce::roundToInt ((float) designDp * (font.getHeight() / design));
        }

        /** The room between a toggle's indicator and its caption. The group
            header is the one toggle with its own gap: its width is measured
            by headerWidthFor(), so the paint has to keep the same one or the
            header's caption would be a few dp narrower than the measurement
            promised.
        */
        int toggleIndicatorGapFor (const juce::Component& c) const
        {
            namespace wr = upic::ui_metrics::width_roles;
            return upic::buttonIcons::indicatorFor (c)
                     == upic::buttonIcons::ToggleIndicator::disclosure
                ? wr::headerIndicatorGap
                : wr::toggleIndicatorGap;
        }

        /** The width of a button's side icon (0 when it has none). */
        int buttonIconWidth (const juce::Component& c) const
        {
            const auto* button = dynamic_cast<const juce::Button*> (&c);
            if (button == nullptr
                || upic::buttonIcons::drawableFor (*button) == nullptr)
                return 0;
            return upic::ui_metrics::width_roles::buttonIcon;
        }

        /** The width of a combo's arrow zone. */
        int comboArrowWidth() const
        { return upic::ui_metrics::width_roles::comboArrow; }

        /** The room a combo's own furniture takes: the arrow zone and the
            tool icon, if the box carries one. The measurement and the text
            placement below use the same number, so the caption's room is
            the same in both.
        */
        int comboFurnitureWidth (const juce::Component& c) const
        {
            namespace wr = upic::ui_metrics::width_roles;
            int w = wr::comboArrow;
            if (auto* box = dynamic_cast<const juce::ComboBox*> (&c))
                if (upic::buttonIcons::toolDrawable (*box) != nullptr)
                    w += wr::comboToolIcon;
            return w;
        }

        /** The width a control needs for its whole caption. The role is the
            control's own: a toggle, a button or a combo - or the role the
            control names for itself (P3).
        */
        int widthFor (const juce::Component* c, const juce::String& caption,
                      const juce::Font& font) const
        {
            namespace wr = upic::ui_metrics::width_roles;
            const int textW = juce::GlyphArrangement::getStringWidthInt (font, caption);
            if (caption.isEmpty())
                return upic::ui_metrics::roleWidth (0, 0, wr::iconOnlyButton, 0);

            // A control that names its own role keeps it: the symbol button
            // plays the icon-only role's width and draws its mark, and the
            // dense row's controls keep the dense row's floors.
            if (c != nullptr)
            {
                if (isSymbolButton (*c))
                    return upic::ui_metrics::roleWidth (textW, 0,
                               wr::iconOnlyButton, 0);
                if (isDenseButton (*c))
                    return upic::ui_metrics::roleWidth (textW, 0,
                               upic::ui_metrics::control_roles::denseButtonMin,
                               wr::denseButtonGap);
                if (isDenseCombo (*c))
                    return upic::ui_metrics::roleWidth (textW,
                               comboFurnitureWidth (*c),
                               upic::ui_metrics::control_roles::denseComboMin,
                               wr::comboArrowGap);

                // The shape presets draw their miniature shape with the
                // caption under it, so their width is the compact role's
                // width - not the text button's.
                if (auto* b = dynamic_cast<const juce::TextButton*> (c))
                    if (upic::buttonIcons::compactShapeButton (*b))
                        return compactShapeWidthFor (*b);
            }

            if (auto* t = dynamic_cast<const juce::ToggleButton*> (c))
            {
                // P6: the mixer switch carries its letter IN the plate, so
                // the caption is not beside it: the button is the compact
                // pair's width.
                if (upic::buttonIcons::indicatorFor (*t)
                    == upic::buttonIcons::ToggleIndicator::letterPlate)
                    return upic::ui_metrics::roleWidth (0,
                               toggleIndicatorWidth (*t, font),
                               upic::ui_metrics::muteSoloCompact, 0);
                return upic::ui_metrics::roleWidth (textW,
                           toggleIndicatorWidth (*t, font),
                           wr::textToggle, toggleIndicatorGapFor (*t));
            }

            if (auto* b = dynamic_cast<const juce::TextButton*> (c))
                return upic::ui_metrics::roleWidth (textW,
                           buttonIconWidth (*b),
                           wr::textButton, wr::buttonIconGap);

            if (c != nullptr)
                return upic::ui_metrics::roleWidth (textW,
                           comboFurnitureWidth (*c),
                           wr::combo, wr::comboArrowGap);

            return textW;
        }

        /** The caption font of the compact shape row: the miniature shape
            sits above the caption, so the caption is drawn in a small, fixed
            size. The measurement below uses the same font, so the caption
            that is measured is the caption that is drawn.
        */
        juce::Font compactCaptionFont() const
        {
            return designButtonFont().withHeight (10.0f);
        }

        /** The width a compact shape preset needs: its caption under its
            miniature shape. The caption keeps the same two dp of room the
            paint keeps, and the caption is drawn in the compact font.
        */
        int compactShapeWidthFor (const juce::TextButton& b) const
        {
            const int textW = textWidth (compactCaptionFont(), b.getButtonText());
            return upic::ui_metrics::roleWidth (textW, 0,
                       upic::ui_metrics::control_roles::compactShapeMin, 0);
        }

        /** The width a group header needs. The header is a toggle with a
            larger minimum and a larger trailing room: that is the role
            difference, not a second formula.
        */
        int headerWidthFor (const juce::Component* c, const juce::String& caption,
                            const juce::Font& font) const
        {
            namespace wr = upic::ui_metrics::width_roles;
            const int textW = juce::GlyphArrangement::getStringWidthInt (font, caption);
            const int indicator = (c != nullptr) ? toggleIndicatorWidth (*c, font) : 0;
            return upic::ui_metrics::roleWidth (textW, indicator,
                       wr::groupHeader, wr::headerIndicatorGap);
        }

        /** The width a control needs for its whole caption, in DESIGN
            units: the layout's scale multiplies it when the control is
            placed. This is the measurement the layout uses - a control
            that lays itself out asks here, so the two cannot drift.
        */
        int designWidthFor (const juce::Component* c, const juce::String& caption) const
        {
            const bool isToggle = dynamic_cast<const juce::ToggleButton*> (c) != nullptr;
            return widthFor (c, caption, isToggle ? designToggleFont (c)
                                                   : designButtonFont (c));
        }

        /** The floor a control's role promises, in design units: the width
            below which the control is too narrow for its own role. An
            icon-only control (the narrow Exit) has the icon-only floor -
            the caption is not drawn there at all - and a control that names
            its own role keeps that role's floor.
        */
        int roleMinimumFor (const juce::Component* c) const
        {
            namespace wr = upic::ui_metrics::width_roles;
            if (c == nullptr) return 0;

            if (isSymbolButton (*c))
                return wr::iconOnlyButton;
            if (isDenseButton (*c))
                return upic::ui_metrics::control_roles::denseButtonMin;
            if (isDenseCombo (*c))
                return upic::ui_metrics::control_roles::denseComboMin;

            if (auto* b = dynamic_cast<const juce::TextButton*> (c))
            {
                if (upic::buttonIcons::compactShapeButton (*b))
                    return upic::ui_metrics::control_roles::compactShapeMin;
                if (buttonCaptionLayout (*b).iconOnly)
                    return wr::iconOnlyButton;
                return wr::textButton;
            }
            if (dynamic_cast<const juce::ToggleButton*> (c) != nullptr)
            {
                // P6: the mixer switch is the compact M/S pair: its letter
                // is in the plate, so the button is the compact pair's
                // width and not the text toggle's.
                if (upic::buttonIcons::indicatorFor (*c)
                    == upic::buttonIcons::ToggleIndicator::letterPlate)
                    return upic::ui_metrics::muteSoloCompact;
                return wr::textToggle;
            }
            if (dynamic_cast<const juce::ComboBox*> (c) != nullptr)
                return wr::combo;
            return 0;
        }

        /** True when the control names the symbol-button role for itself:
            a small square whose caption is a symbol rather than a word.
        */
        static bool isSymbolButton (const juce::Component& c)
        {
            return upic::buttonIcons::declaredRole (c)
                     == upic::ui_metrics::control_roles::symbolButton;
        }

        /** True when the control plays the dense row's button role: a row
            that shares its width between its controls.
        */
        static bool isDenseButton (const juce::Component& c)
        {
            return upic::buttonIcons::declaredRole (c)
                     == upic::ui_metrics::control_roles::denseButton;
        }

        /** True when the control plays the dense row's combo role.
        */
        static bool isDenseCombo (const juce::Component& c)
        {
            return upic::buttonIcons::declaredRole (c)
                     == upic::ui_metrics::control_roles::denseCombo;
        }

        // Paint icons as an addition to the ORIGINAL visible label, never as
        // a replacement. On short buttons use icon+text; on narrow buttons
        // stack a small symbol above the text. When a control is too small
        // for both, the original JUCE text takes priority over the icon.
        //
        // P3: every caption is ONE line. A caption that does not fit is
        // ellipsized by the fitted text (the tooltip carries the whole
        // caption - the layout sets it), and it is never wrapped onto a
        // second line inside a 26 dp row.

        /** Where a button's caption goes, and whether it has to be
            ellipsized. The paint below and the tooltip rule read the same
            layout, so a caption that is ellipsized is known to be
            ellipsized.
        */
        struct ButtonCaptionLayout
        {
            juce::Rectangle<int> area;       // the caption's own room
            juce::Font font { juce::FontOptions {} }; // the font the caption is drawn in
            bool ellipsized = false;          // the caption does not fit
            bool iconBeside = false;          // the icon sits left of the caption
            int iconX = 0, iconSize = 0;      // the icon's place (iconBeside)
            bool shapeRow = false;            // the miniature shape above the caption
            bool iconOnly = false;            // the caption is not drawn at all
        };

        static int textWidth (const juce::Font& font, const juce::String& text)
        {
            if (text.isEmpty()) return 0;
            return juce::GlyphArrangement::getStringWidthInt (font, text);
        }

        ButtonCaptionLayout buttonCaptionLayout (const juce::TextButton& button) const
        {
            namespace wr = upic::ui_metrics::width_roles;
            ButtonCaptionLayout out;
            const auto bounds = button.getLocalBounds();
            const auto label = button.getButtonText();
            out.font = buttonFont (&button);

            const auto* icon = upic::buttonIcons::drawableFor (button);
            if (icon == nullptr)
            {
                out.area = bounds.reduced (wr::buttonPadding / 2, 0);
                out.ellipsized = textWidth (out.font, label) > out.area.getWidth();
                return out;
            }

            if (label.isEmpty())
            {
                out.iconOnly = true;
                return out;
            }

            // The icon sits beside the caption when the caption's MEASURED
            // width leaves room for it - the same measurement the layout
            // used to give the button its width (P3).
            const int sideIconSize = juce::jmax (0, juce::jmin (wr::buttonIcon,
                                                bounds.getHeight() - 6));
            const int labelWidth = textWidth (out.font, label);
            const bool compactPreset = upic::buttonIcons::compactShapeButton (button);
            const bool forceInline = upic::buttonIcons::inlineIcon (button);
            const bool sideBySide = forceInline
                || (! compactPreset
                    && bounds.getWidth() >= labelWidth + sideIconSize
                                           + wr::buttonIconGap);

            // P1: the narrow Exit is the icon-only fallback; its caption
            // stays on the button for the tooltip and the accessibility
            // layer, but the 32 dp cell shows only the cross.
            if (! sideBySide && label == "Exit")
            {
                out.iconOnly = true;
                return out;
            }

            if (sideBySide && sideIconSize > 0)
            {
                // v1.34.4: the wave and env window's buttons centre the
                // icon+caption block - the icon sits right before the text.
                out.iconBeside = true;
                out.iconSize = sideIconSize;
                out.iconX = 4;
                if (forceInline)
                {
                    const int blockW = juce::jmin (bounds.getWidth() - 4,
                                                   sideIconSize + 3 + labelWidth);
                    out.iconX = (bounds.getWidth() - blockW) / 2;
                    out.area = juce::Rectangle<int> (out.iconX + sideIconSize + 3,
                                                     bounds.getY(),
                                                     juce::jmax (1, blockW - sideIconSize - 3),
                                                     bounds.getHeight());
                }
                else
                {
                    out.area = bounds.withTrimmedLeft (out.iconX + sideIconSize + 3)
                                       .withTrimmedRight (wr::trailing);
                }
                out.ellipsized = labelWidth > out.area.getWidth();
                return out;
            }

            // The waveform/envelope preset row is about 26px high. Even
            // there, show BOTH the miniature actual shape and its original
            // caption (Sine, Saw, Sqr, Tri, Noise, Smooth, Norm, etc.).
            if (bounds.getHeight() >= 19 && bounds.getWidth() >= 16)
            {
                out.shapeRow = true;
                const int topPadding = 1;
                const int iconSize = juce::jlimit (7, 12, (bounds.getHeight() - 4) / 2);
                const int labelTop = topPadding + iconSize + 1;
                out.font = out.font.withHeight (juce::jlimit (7.0f, 10.0f,
                    (float) (bounds.getHeight() - labelTop) * 0.94f));
                out.area = bounds.withTrimmedTop (labelTop).reduced (1, 0);
                out.ellipsized = textWidth (out.font, label) > out.area.getWidth();
                return out;
            }

            // Very small controls retain the readable original text rather
            // than silently becoming pictogram-only buttons. P3: the
            // caption is one line here too - it is ellipsized when it does
            // not fit, and the tooltip carries the whole caption.
            out.area = bounds.reduced (wr::buttonPadding / 2, 0);
            out.ellipsized = labelWidth > out.area.getWidth();
            return out;
        }

        /** True when a toggle's caption does not fit the room the paint
            gives it. The mixer's letter plate carries its letter IN the
            plate, so it never has a caption to fit.
        */
        bool toggleCaptionIsEllipsized (const juce::ToggleButton& button) const
        {
            namespace wr = upic::ui_metrics::width_roles;
            if (upic::buttonIcons::indicatorFor (button)
                == upic::buttonIcons::ToggleIndicator::letterPlate)
                return false;
            const auto font = toggleFont (&button);
            const auto area = button.getLocalBounds()
                                  .withTrimmedLeft (toggleIndicatorWidth (button, font)
                                                    + toggleIndicatorGapFor (button))
                                  .withTrimmedRight (wr::trailing);
            return textWidth (font, button.getButtonText()) > area.getWidth();
        }

        /** True when a control's caption does not fit the room the paint
            gives it: the caption is ellipsized, so the control's tooltip
            has to carry the whole caption (P3).
        */
        bool captionIsEllipsized (const juce::Component& c) const
        {
            if (auto* t = dynamic_cast<const juce::ToggleButton*> (&c))
                return toggleCaptionIsEllipsized (*t);
            if (auto* b = dynamic_cast<const juce::TextButton*> (&c))
                return buttonCaptionLayout (*b).ellipsized;
            if (auto* cb = dynamic_cast<const juce::ComboBox*> (&c))
            {
                const int area = cb->getWidth() - comboFurnitureWidth (*cb)
                                 - upic::ui_metrics::width_roles::comboArrowGap;
                return textWidth (buttonFont (cb), cb->getText()) > area;
            }
            return false;
        }

        /** The room a control's caption gets: the width of the area the
            paint draws it in. A control that draws no caption at all (the
            icon-only Exit, the mixer's letter plate) answers -1, and so
            does a control that is not a caption carrier.
        */
        int captionRoomWidth (const juce::Component& c) const
        {
            namespace wr = upic::ui_metrics::width_roles;
            if (auto* t = dynamic_cast<const juce::ToggleButton*> (&c))
            {
                if (upic::buttonIcons::indicatorFor (*t)
                    == upic::buttonIcons::ToggleIndicator::letterPlate)
                    return -1;
                const auto font = toggleFont (t);
                return t->getLocalBounds()
                         .withTrimmedLeft (toggleIndicatorWidth (*t, font)
                                           + toggleIndicatorGapFor (*t))
                         .withTrimmedRight (wr::trailing).getWidth();
            }
            if (auto* b = dynamic_cast<const juce::TextButton*> (&c))
            {
                const auto layout = buttonCaptionLayout (*b);
                return layout.iconOnly ? -1 : layout.area.getWidth();
            }
            if (auto* cb = dynamic_cast<const juce::ComboBox*> (&c))
                return cb->getWidth() - comboFurnitureWidth (*cb)
                     - wr::comboArrowGap;
            return -1;
        }

        /** The width of a control's caption in the font the paint draws it
            in. The self-test reads it next to the room above, so a caption
            that does not fit is known to be ellipsized rather than
            clipped.
        */
        int captionTextWidth (const juce::Component& c) const
        {
            if (auto* t = dynamic_cast<const juce::ToggleButton*> (&c))
            {
                if (upic::buttonIcons::indicatorFor (*t)
                    == upic::buttonIcons::ToggleIndicator::letterPlate)
                    return 0;
                return textWidth (toggleFont (t), t->getButtonText());
            }
            if (auto* b = dynamic_cast<const juce::TextButton*> (&c))
            {
                const auto layout = buttonCaptionLayout (*b);
                return layout.iconOnly ? 0
                     : textWidth (layout.font, b->getButtonText());
            }
            if (auto* cb = dynamic_cast<const juce::ComboBox*> (&c))
                return textWidth (buttonFont (cb), cb->getText());
            return 0;
        }

        void drawButtonText (juce::Graphics& g, juce::TextButton& button,
                             bool, bool) override
        {
            const auto layout = buttonCaptionLayout (button);
            const auto bounds = button.getLocalBounds();
            const auto* icon = upic::buttonIcons::drawableFor (button);

            if (layout.iconOnly)
            {
                if (icon != nullptr)
                {
                    const float sz = (float) juce::jmax (0, juce::jmin (bounds.getWidth(),
                                                                        bounds.getHeight()) - 4);
                    if (sz > 0.0f)
                        icon->drawWithin (g, { ((float) bounds.getWidth() - sz) * 0.5f,
                                                ((float) bounds.getHeight() - sz) * 0.5f, sz, sz },
                                          juce::RectanglePlacement::centred,
                                          button.isEnabled() ? 1.0f : 0.42f);
                }
                return;
            }

            if (layout.iconBeside)
            {
                const int iconY = (bounds.getHeight() - layout.iconSize) / 2;
                icon->drawWithin (g, { (float) layout.iconX, (float) iconY,
                                       (float) layout.iconSize, (float) layout.iconSize },
                                  juce::RectanglePlacement::centred,
                                  button.isEnabled() ? 1.0f : 0.42f);
            }
            else if (layout.shapeRow)
            {
                const int topPadding = 1;
                const int iconSize = juce::jlimit (7, 12, (bounds.getHeight() - 4) / 2);
                icon->drawWithin (g, { (float) (bounds.getWidth() - iconSize) * 0.5f,
                                       (float) topPadding, (float) iconSize, (float) iconSize },
                                  juce::RectanglePlacement::centred,
                                  button.isEnabled() ? 1.0f : 0.42f);
            }

            g.setFont (layout.font);
            g.setColour (button.findColour (button.getToggleState()
                ? juce::TextButton::textColourOnId : juce::TextButton::textColourOffId));
            if (! button.isEnabled()) g.setOpacity (0.5f);
            g.drawFittedText (button.getButtonText(), layout.area,
                              juce::Justification::centred, 1, 0.55f);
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
                icon->drawWithin (g, { 6.0f, ((float) height - sz) * 0.5f, sz, sz },
                                  juce::RectanglePlacement::centred, box.isEnabled() ? 1.0f : 0.4f);
            }
        }

        void positionComboBoxText (juce::ComboBox& box, juce::Label& label) override
        {
            // P3: the caption's room is the room the measurement promised:
            // the arrow zone and the gap beside it come off the right, the
            // tool icon (when the box carries one) comes off the left.
            namespace wr = upic::ui_metrics::width_roles;
            const int icon = upic::buttonIcons::toolDrawable (box) != nullptr
                             ? wr::comboToolIcon : 0;
            label.setBounds (icon, 1,
                             box.getWidth() - icon - comboArrowWidth()
                               - wr::comboArrowGap,
                             box.getHeight() - 2);
            label.setFont (getComboBoxFont (box));
            // P3: one line. A caption that does not fit is ellipsized (the
            // tooltip carries the whole text - the layout sets it).
            label.setMinimumHorizontalScale (1.0f);
        }
        juce::Font getComboBoxFont (juce::ComboBox& b) override { return buttonFont (&b); }
        juce::Font getLabelFont (juce::Label& l) override
        {
            // A combo's own label already carries the scaled font (the look
            // and feel gave it the button font), so it is not scaled again:
            // P3 wants the measurement and the paint to agree, and the
            // measurement uses the button font.
            if (dynamic_cast<juce::ComboBox*> (l.getParentComponent()) != nullptr)
                return l.getFont();
            const auto& f = l.getFont();
            // P9: the label's family and spacing travel with its scaled
            // size. The weight stays plain, as this look and feel has always
            // drawn labels, so the modern rendering does not move.
            juce::FontOptions opt (f.getHeight() * uiScale);
            if (f.getTypefaceName() != juce::Font::getDefaultSansSerifFontName())
                opt = opt.withName (f.getTypefaceName());
            if (! upic::exactlyEqual (f.getExtraKerningFactor(), 0.0f))
                opt = opt.withKerningFactor (f.getExtraKerningFactor());
            return withDefaultMetrics (opt);
        }

        // v1.34.5: the status line stays on one line. Label's default draw
        // wraps to a second line whenever the label happens to be tall
        // enough, which the shrink-to-fit layout can produce; the status
        // card is measured to that single line instead.
        void drawLabel (juce::Graphics& g, juce::Label& label) override
        {
            // P3: a combo's own label is the combo's caption, and it is ONE
            // line. JUCE's default draws as many lines as the label is tall
            // and clips the rest, so the caption is drawn here with the
            // fitted text: one line, and an ellipsis when it does not fit
            // (the tooltip carries the whole caption).
            if (dynamic_cast<juce::ComboBox*> (label.getParentComponent()) != nullptr)
            {
                g.fillAll (label.findColour (juce::Label::backgroundColourId));

                if (! label.isBeingEdited())
                {
                    const auto alpha = label.isEnabled() ? 1.0f : 0.5f;
                    const juce::Font font (getLabelFont (label));
                    g.setColour (label.findColour (juce::Label::textColourId)
                                      .withMultipliedAlpha (alpha));
                    g.setFont (font);
                    const auto textArea = getLabelBorderSize (label)
                                              .subtractedFrom (label.getLocalBounds());
                    g.drawFittedText (label.getText(), textArea,
                                      label.getJustificationType(), 1, 1.0f);
                    g.setColour (label.findColour (juce::Label::outlineColourId)
                                      .withMultipliedAlpha (alpha));
                }
                else if (label.isEnabled())
                {
                    g.setColour (label.findColour (juce::Label::outlineColourId));
                }

                g.drawRect (label.getLocalBounds());
                return;
            }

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
        //
        // P3: the caption is ONE line in both branches - the indicator's
        // room is the same number the measurement used, and a caption that
        // does not fit is ellipsized (the tooltip carries the whole
        // caption).
        //
        // P6: the INDICATOR is the control's role, never its caption. The
        // disclosure draws a chevron, the parameter switch the tick box,
        // the mode toggle the coloured icon plate and the mixer switch its
        // own letter. A caption that happens to match the icon table (the
        // File and the Sieve group headers) cannot turn a tick box into a
        // plate any more.
        void drawToggleButton (juce::Graphics& g, juce::ToggleButton& button,
                               bool highlighted, bool down) override
        {
            namespace wr = upic::ui_metrics::width_roles;
            namespace ind = upic::ui_metrics::indicator_roles;
            const auto font = toggleFont (&button);
            const auto indicatorW = toggleIndicatorWidth (button, font);

            switch (upic::buttonIcons::indicatorFor (button))
            {
                case upic::buttonIcons::ToggleIndicator::disclosure:
                {
                    // the group's chevron: down when the group is open,
                    // right when it is closed.
                    const float top = ((float) button.getHeight() - (float) indicatorW) * 0.5f;
                    const float x = 3.0f;
                    const float w = (float) indicatorW;
                    juce::Path p;
                    if (button.getToggleState())
                    {
                        p.startNewSubPath (x, top);
                        p.lineTo (x + w, top);
                        p.lineTo (x + w * 0.5f, top + w);
                    }
                    else
                    {
                        p.startNewSubPath (x, top);
                        p.lineTo (x + w, top + w * 0.5f);
                        p.lineTo (x, top + w);
                    }
                    p.closeSubPath();
                    g.setColour (button.findColour (juce::ToggleButton::textColourId));
                    if (! button.isEnabled()) g.setOpacity (0.5f);
                    g.fillPath (p);
                    g.setFont (font);
                    g.drawFittedText (button.getButtonText(),
                                      button.getLocalBounds()
                                             .withTrimmedLeft (indicatorW
                                               + toggleIndicatorGapFor (button))
                                             .withTrimmedRight (wr::trailing),
                                      juce::Justification::centredLeft, 1, 0.55f);
                    return;
                }

                case upic::buttonIcons::ToggleIndicator::letterPlate:
                {
                    // the mixer's M/S pair: a small square with the letter
                    // IN it. The letter is the caption, so it is not
                    // repeated beside the plate.
                    const float w = (float) indicatorW;
                    const float top = ((float) button.getHeight() - w) * 0.5f;
                    const juce::Rectangle<float> plate (4.0f, top, w, w);
                    const auto accent = button.findColour (juce::ToggleButton::tickColourId);
                    g.setColour (accent.withAlpha (button.getToggleState() ? 0.55f : 0.14f));
                    g.fillRoundedRectangle (plate, 3.0f);
                    if (button.getToggleState())
                    {
                        g.setColour (accent.withAlpha (0.9f));
                        g.drawRoundedRectangle (plate, 3.0f, 1.1f);
                    }
                    g.setColour (button.findColour (juce::ToggleButton::textColourId));
                    g.setFont (font);
                    if (! button.isEnabled()) g.setOpacity (0.5f);
                    g.drawText (button.getButtonText(), plate,
                                juce::Justification::centred, false);
                    return;
                }

                case upic::buttonIcons::ToggleIndicator::iconPlate:
                {
                    // P6: the role decides. A mode toggle wears the plate
                    // whatever its width is; a caption that does not fit is
                    // ellipsized and the tooltip carries it whole.
                    const auto* icon = upic::buttonIcons::toggleDrawableFor (button);
                    if (icon != nullptr)
                    {
                        const float sz = (float) indicatorSize (ind::iconPlate, font);
                        const float top = ((float) button.getHeight() - sz) * 0.5f;
                        const auto accent = button.findColour (juce::ToggleButton::tickColourId);
                        // The coloured icon plate is an explicit indicator
                        // of the toggle's on/off state, replacing the
                        // default tick box.
                        g.setColour (accent.withAlpha (button.getToggleState() ? 0.37f : 0.10f));
                        g.fillRoundedRectangle ({ (float) ind::iconPlatePad, top - 2.0f,
                                                  sz + 5.0f, sz + 4.0f }, 3.0f);
                        if (button.getToggleState())
                        {
                            g.setColour (accent.withAlpha (0.9f));
                            g.drawRoundedRectangle ({ (float) ind::iconPlatePad, top - 2.0f,
                                                      sz + 5.0f, sz + 4.0f }, 3.0f, 1.1f);
                        }
                        icon->drawWithin (g, { (float) ind::iconPlatePad + 2.0f, top, sz, sz },
                                          juce::RectanglePlacement::centred,
                                          button.isEnabled() ? 1.0f : 0.42f);
                        g.setColour (button.findColour (juce::ToggleButton::textColourId));
                        g.setFont (font);
                        if (! button.isEnabled()) g.setOpacity (0.5f);
                        g.drawFittedText (button.getButtonText(),
                                          button.getLocalBounds().withTrimmedLeft ((int) sz
                                                 + wr::toggleIndicatorGap)
                                                     .withTrimmedRight (wr::trailing),
                                          juce::Justification::centredLeft, 1, 0.55f);
                        return;
                    }
                    break;   // no icon of its own: the tick box below
                }

                case upic::buttonIcons::ToggleIndicator::tickBox:
                default:
                    break;
            }

            const float tickWidth = (float) indicatorW;
            drawTickBox (g, button, 4.0f, ((float) button.getHeight() - tickWidth) * 0.5f,
                         tickWidth, tickWidth, button.getToggleState(), button.isEnabled(),
                         highlighted, down);
            g.setColour (button.findColour (juce::ToggleButton::textColourId));
            g.setFont (font);
            if (! button.isEnabled()) g.setOpacity (0.5f);
            g.drawFittedText (button.getButtonText(),
                              button.getLocalBounds()
                                     .withTrimmedLeft (toggleIndicatorWidth (button, font)
                                         + toggleIndicatorGapFor (button))
                                     .withTrimmedRight (wr::trailing),
                              juce::Justification::centredLeft, 1, 0.55f);
        }
    };
}
