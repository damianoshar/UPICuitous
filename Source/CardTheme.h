#pragma once

//==============================================================================
// R5.12 (the review's R055): the card's look.
//
// Every shell that draws a card draws the same frame: the backdrop behind the
// card, the card's own surface, the card's border and the corner radius.
// The eight shells used to write those values again, once each:
//
//     g.fillAll (juce::Colour (0xcc000000));
//     auto card = cardRect();
//     g.setColour (juce::Colour (0xff1e1e26));
//     g.fillRoundedRectangle (card.toFloat(), 6.0f);
//     g.setColour (juce::Colour (0xff34343f));
//     g.drawRoundedRectangle (card.toFloat().reduced (0.5f), 6.0f, 1.0f);
//
// This header is that frame: the roles the card is drawn with. R5.11 moved
// the card's *geometry* (`Source/OverlayCard.h`); this is the card's *look*.
//
// R5.21 moved the values: they live in the theme registry
// (`Source/ThemeRegistry.h`), one value set per theme, and this header is
// the door into the active theme's card roles.
//
// It holds no widget and no document, and it is free of JUCE: the colours are
// ARGB values and the radius is a number, so the frame can be checked
// without a window.
//
// The rest of the app's colours - the panels' lists, the plots, the text -
// are still the shells' own, and they are not in the registry yet. They move
// with the rest of the theme registry (the review's R055), not with the
// card's frame.
//==============================================================================

#include "ThemeRegistry.h"

namespace upic::card_theme
{
    /** The card's look: the active theme's card roles. */
    using Look = CardLook;

    /** The card's look, as the active theme holds it.

        The roles are the members of `Look`: the backdrop, the card's own
        surface, its border, the border's width, the corner radius and the
        border's inset. */
    inline const Look& look()
    {
        return theme_registry::active().card;
    }
}
