#pragma once

//==============================================================================
// R5.15 (the review's R055): the lists' look.
//
// Three list-based cards draw the same list: the amplitude tables' bank, the
// mixer's channel list and the arc-group panel's list. Each used to write
//
//     g.setColour (juce::Colour (0xff14141a));
//     g.fillRect (list);
//     g.setColour (juce::Colour (0xff34343f));
//     g.drawRect (list, 1);
//     ...
//     if (i == sel)
//     {
//         g.setColour (juce::Colour (0xff2c3e58));
//         g.fillRect (row);
//     }
//
// This header is that look: the list's surface, its border, the selected
// row's fill and the border's width. R5.12 moved the card's look
// (`Source/CardTheme.h`) and R5.14 the canvases'
// (`Source/CanvasTheme.h`); this is the lists'.
//
// R5.21 moved the values: they live in the theme registry
// (`Source/ThemeRegistry.h`), one value set per theme, and this header is
// the door into the active theme's list roles.
//
// It holds no widget and no document, and it is free of JUCE: the colours are
// ARGB values and the width is a number, so the look can be checked without a
// window.
//
// The rows are not the look: the row height, the colour chip, the row's inset
// and the text stay with the panels. The text's colour moves with the
// typography, not with the list's surface.
//==============================================================================

#include "ThemeRegistry.h"

namespace upic::list_theme
{
    /** The list's look: the active theme's list roles. */
    using Look = ListLook;

    /** The list's look, as the active theme holds it.

        The roles are the members of `Look`: the surface, the border, the
        selected row's fill and the border's width. */
    inline const Look& look()
    {
        return theme_registry::active().list;
    }
}
