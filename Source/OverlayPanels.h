#pragma once

//==============================================================================
// The in-app overlays.
//
// The app cannot use a floating dialog window: on Android there is no title
// bar and no close button, so a DialogWindow could never be dismissed. Both
// overlays are therefore plain Components that paint a backdrop and a card,
// and a tap on the backdrop dismisses them.
//
// v1.30 (5.3 refactor): the overlay types moved out of MainComponent.h - they
// are self-contained and do not need any of the app's state.
//==============================================================================
#include <JuceHeader.h>
#include "OverlayCard.h"
#include "CardTheme.h"
#include "TextTheme.h"
#include "TypeTheme.h"   // R5.26: the app's typography, at an edge of its own
#include "UiMetrics.h"
#include "SurfaceTheme.h"     // P10: the surface roles' whole styles
#include "UpicButtonIcons.h"  // P10: the named surface roles

//------------------------------------------------------------------------------//
// The backdrop + card that the audio and the MIDI/OSC settings use. The
// card's contents are laid out by the owner (the card is only the frame).
//------------------------------------------------------------------------------//
struct AudioOverlay : juce::Component
{
    static constexpr int titleH = 28;
    std::function<void()> onDismiss;
    juce::String title { "Audio Settings" };

    AudioOverlay()
    {
        // P10: this shell is a card.
        upic::buttonIcons::declareSurfaceRole (*this,
            upic::ui_metrics::surface_roles::card);
    }

    juce::Rectangle<int> cardRect() const
    {
        // R5.11: the card's rectangle is the overlay shell's rule.
        const auto r = upic::overlay_card::cardFor (upic::overlay_card::Shell::AudioSettings,
                                                    getWidth(), getHeight());
        return juce::Rectangle<int> (r.x, r.y, r.w, r.h);
    }

    void paint(juce::Graphics& g) override
    {
        // R5.12: the card's frame is the theme's frame.
        // P10: the card's surface and title step are its role's style.
        const auto& cardStyle = upic::surface_theme::styleFor (
            upic::ui_metrics::surface_roles::card);
        g.fillAll(juce::Colour(upic::card_theme::look().backdrop));
        auto card = cardRect();
        g.setColour(juce::Colour(cardStyle.colour));
        g.fillRoundedRectangle(card.toFloat(), upic::card_theme::look().radius);
        g.setColour(juce::Colour(upic::card_theme::look().border));
        g.drawRoundedRectangle(card.toFloat().reduced(upic::card_theme::look().borderInset),
                               upic::card_theme::look().radius, upic::card_theme::look().borderWidth);
        g.setFont (upic::type_theme::font (cardStyle.type));
        g.setColour(juce::Colour(upic::card_theme::look().title));
        g.drawText(title, card.reduced(12, 0).removeFromTop(titleH),
                   juce::Justification::centredLeft);
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        // tapping the backdrop dismisses (device changes apply live)
        if (! cardRect().contains(e.getPosition()) && onDismiss != nullptr)
            onDismiss();
    }

    bool keyPressed(const juce::KeyPress& k) override
    {
        if (k.getKeyCode() == juce::KeyPress::escapeKey && onDismiss != nullptr)
        {
            onDismiss();
            return true;
        }
        return false;
    }
};

//------------------------------------------------------------------------------//
// The "Clear page?" warning. Clearing is destructive, so it asks first.
//------------------------------------------------------------------------------//
struct ClearOverlay : juce::Component
{
    static constexpr int titleH = 28;
    std::function<void()> onCancel;
    int pageNumber = 1;

    ClearOverlay()
    {
        // P10: this shell is a card.
        upic::buttonIcons::declareSurfaceRole (*this,
            upic::ui_metrics::surface_roles::card);
    }

    juce::Rectangle<int> cardRect() const
    {
        // R5.11: the card's rectangle is the overlay shell's rule.
        const auto r = upic::overlay_card::cardFor (upic::overlay_card::Shell::ClearPage,
                                                    getWidth(), getHeight());
        return juce::Rectangle<int> (r.x, r.y, r.w, r.h);
    }

    void paint(juce::Graphics& g) override
    {
        // R5.12: the card's frame is the theme's frame.
        // P10: the card's surface is its role's style.
        const auto& cardStyle = upic::surface_theme::styleFor (
            upic::ui_metrics::surface_roles::card);
        g.fillAll(juce::Colour(upic::card_theme::look().backdrop));
        auto card = cardRect();
        g.setColour(juce::Colour(cardStyle.colour));
        g.fillRoundedRectangle(card.toFloat(), upic::card_theme::look().radius);
        g.setColour(juce::Colour(upic::card_theme::look().border));
        g.drawRoundedRectangle(card.toFloat().reduced(upic::card_theme::look().borderInset),
                               upic::card_theme::look().radius, upic::card_theme::look().borderWidth);
        auto inner = card.reduced(16, 0);
        g.setFont (upic::type_theme::font (upic::type_theme::look().warningTitle));
        g.setColour(juce::Colour(upic::text_theme::look().warning));
        g.drawText("Clear page " + juce::String(pageNumber) + "?",
                   inner.removeFromTop(titleH), juce::Justification::centredLeft);
        g.setFont (upic::type_theme::font (upic::type_theme::look().warningCaption));
        g.setColour(juce::Colour(upic::card_theme::look().title));
        inner.removeFromBottom(54);
        g.drawFittedText("This deletes every arc on this page.\nThis cannot be undone.",
                         inner, juce::Justification::centredLeft, 3);
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        if (! cardRect().contains(e.getPosition()) && onCancel != nullptr)
            onCancel();
    }

    bool keyPressed(const juce::KeyPress& k) override
    {
        if (k.getKeyCode() == juce::KeyPress::escapeKey && onCancel != nullptr)
        {
            onCancel();
            return true;
        }
        return false;
    }
};
