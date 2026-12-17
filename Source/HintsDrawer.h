#pragma once

//==============================================================================
// P5: the hints drawer.
//
// The hints - the material inspector's explanation and the keyboard's own
// list - live in a column beside the toolbar's cards, and that column only
// had room on a large window: below the threshold it simply vanished, and
// the Hints toggle still read "on" while nothing was on the screen.
//
// The drawer is the panel's second place: the same two texts, as an
// overlay card over the canvas. The Hints toggle therefore has a visible
// effect at every window size, and "on" always means that the hints are on
// the screen.
//
// The drawer is a shell, like the other overlays: a backdrop and a card.
// The words are the labels' own - the drawer is told them, it does not
// keep a second copy of them.
//==============================================================================

#include <JuceHeader.h>
#include "OverlayCard.h"
#include "CardTheme.h"
#include "TypeTheme.h"
#include "UiMetrics.h"
#include "SurfaceTheme.h"     // P10: the surface roles' whole styles
#include "UpicButtonIcons.h"  // P10: the named surface roles

struct HintsDrawer : juce::Component
{
    static constexpr int titleH = 28;

    HintsDrawer()
    {
        // P10: this shell is a card.
        upic::buttonIcons::declareSurfaceRole (*this,
            upic::ui_metrics::surface_roles::card);
    }

    /** The two texts the drawer shows. */
    void setTexts (const juce::String& material, const juce::String& keyboard)
    {
        materialText = material;
        keyboardText = keyboard;
        repaint();
    }

    /** The fonts the two texts are drawn with. The shell owns them: they
        follow the layout's scale, like the sidebar's labels do.
    */
    void setFonts (const juce::Font& material, const juce::Font& keyboard,
                   float materialLeading = 1.0f, float keyboardLeading = 1.0f)
    {
        materialFont = material;
        keyboardFont = keyboard;
        materialLineHeight = materialLeading;
        keyboardLineHeight = keyboardLeading;
        repaint();
    }

    /** The card's rectangle inside the window. */
    juce::Rectangle<int> cardRect() const
    {
        const auto r = upic::overlay_card::cardFor (upic::overlay_card::Shell::Hints,
                                                    getWidth(), getHeight());
        return juce::Rectangle<int> (r.x, r.y, r.w, r.h);
    }

    /** The two texts' rectangles inside the card. */
    void contentRects (juce::Rectangle<int>& material,
                       juce::Rectangle<int>& keyboard) const
    {
        auto inner = cardRect().reduced (upic::overlay_card::kPaddingX,
                                         upic::overlay_card::kPaddingY);
        inner.removeFromTop (titleH);

        // The material hint takes the room its own lines need; the
        // keyboard hint takes what is left.
        namespace resp = upic::ui_metrics::responsive;
        const int matLines = countLines (materialText);
        const int matH = juce::jmin (inner.getHeight(),
                                     juce::jmax (resp::hintsLabelMinHeight,
                                                 matLines * resp::hintsLabelLineHeight
                                                     + resp::hintsLabelPad));
        material = inner.removeFromTop (matH);
        keyboard = inner;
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
        g.drawText ("Hints", card.reduced (12, 0).removeFromTop (titleH),
                    juce::Justification::centredLeft);

        juce::Rectangle<int> material, keyboard;
        contentRects (material, keyboard);
        drawLines (g, materialText, materialFont, material, materialLineHeight);
        drawLines (g, keyboardText, keyboardFont, keyboard, keyboardLineHeight);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        // a tap on the backdrop dismisses the drawer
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

    /** Called when the drawer is dismissed. */
    std::function<void()> onDismiss;

    static int countLines (const juce::String& text)
    {
        int n = 1;
        for (int i = 0; i < text.length(); ++i)
            if (text[i] == static_cast<juce_wchar> ('\n')) ++n;
        return n;
    }

private:
    static void drawLines (juce::Graphics& g, const juce::String& text,
                           const juce::Font& font, juce::Rectangle<int> area,
                           float lineHeight = 1.0f)
    {
        if (text.isEmpty()) return;
        g.setFont (font);
        const int lh = juce::jmax (1, juce::roundToInt (font.getHeight() * lineHeight));
        int y = area.getY();
        juce::String line;
        for (int i = 0; i <= text.length(); ++i)
        {
            const bool atEnd = i == text.length();
            const juce_wchar c = atEnd ? juce_wchar ('\n') : text[i];
            if (c == static_cast<juce_wchar> ('\n'))
            {
                if (y >= area.getBottom()) break;
                g.drawText (line, juce::Rectangle<int> (area.getX(), y,
                                                        area.getWidth(), lh),
                            juce::Justification::topLeft);
                y += lh;
                line.clear();
            }
            else if (! atEnd)
            {
                line += c;
            }
        }
    }

    juce::String materialText, keyboardText;
    juce::Font materialFont { upic::type_theme::font (upic::type_theme::look().body) };
    juce::Font keyboardFont { upic::type_theme::font (upic::type_theme::look().body) };
    float materialLineHeight = 1.0f;
    float keyboardLineHeight = 1.0f;
};
