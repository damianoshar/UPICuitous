#pragma once

//==============================================================================
// R5.14 (the review's R055 and R053): the canvas's look.
//
// Every plotting surface draws the same canvas: a fill and a one-pixel
// border. The overlay cards' canvases are dark (0xff14141a) with a blue
// frame (0xff3a4a6a); the main window's inspector canvases are the card's
// surface (0xff1e1e26) with the card's border (0xff34343f).
//
// Eight surfaces used to write those values again:
//
//     g.setColour (juce::Colour (fill));
//     g.fillRect (plot);
//     g.setColour (juce::Colour (border));
//     g.drawRect (plot, 1);
//
// This header is that look: the two roles' fill and border, and the border's
// width. R5.12 moved the card's look (`Source/CardTheme.h`); this is the
// canvas's.
//
// R5.21 moved the values: they live in the theme registry
// (`Source/ThemeRegistry.h`), one value set per theme, and this header is
// the door into the active theme's canvas roles.
//
// It holds no widget and no document, and it is free of JUCE: the colours are
// ARGB values and the width is a number, so the look can be checked without a
// window.
//
// The lists' fill and border are not canvases, and they keep their own roles
// until the registry says otherwise. The same value can be two roles: the
// inspector canvas's fill is the card's fill today, and the overlay canvas's
// fill is the lists' fill today; the roles are named here so they can move
// apart.
//==============================================================================

#include "ThemeRegistry.h"

namespace upic::canvas_theme
{
    /** One canvas role's look: its surface and its border. */
    using Look = CanvasLook;

    /** The canvases' look: the active theme's canvas roles. */
    using Looks = CanvasLooks;

    /** The canvases' look, as the active theme holds it.

        The two surfaces are `look().overlay` and `look().inspector`; each
        has a fill and a border. The border's width is shared. */
    inline const Looks& look()
    {
        return theme_registry::active().canvas;
    }
}
