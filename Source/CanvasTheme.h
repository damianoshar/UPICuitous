#pragma once

//==============================================================================
// R5.14 (the review's R055 and R053): the canvas's look.
//
// Every plotting surface draws the same canvas: a fill and a one-pixel
// border. The overlay cards' canvases are dark (0xff14141a) with a blue
// frame (0xff3a4a6a); the main window's inspector canvases are the card's
// surface (0xff1e1e26) with the card's border (0xff34343f).
//
// Eight surfaces wrote those values again:
//
//     g.setColour (juce::Colour (fill));
//     g.fillRect (plot);
//     g.setColour (juce::Colour (border));
//     g.drawRect (plot, 1);
//
// This header is that look: the two roles' fill and border, and the border's
// width, written down once. R5.12 moved the card's look
// (`Source/CardTheme.h`); this is the canvas's.
//
// It holds no widget and no document, and it is free of JUCE: the colours are
// ARGB values and the width is a number, so the look can be checked without a
// window.
//
// The lists' fill and border are not canvases, and they keep their own
// literals until the theme registry says otherwise. The same value can be two
// roles: the inspector canvas's fill is the card's fill today, and the
// overlay canvas's fill is the lists' fill today; the roles are named here so
// they can move apart.
//==============================================================================

#include <cstdint>

namespace upic::canvas_theme
{
    /** One canvas role's look: its surface and its border. */
    struct Look
    {
        std::uint32_t fill = 0;
        std::uint32_t border = 0;
    };

    /** The overlay cards' plotting surfaces. */
    constexpr Look kOverlay { 0xff14141a, 0xff3a4a6a };

    /** The main window's inspector surfaces. */
    constexpr Look kInspector { 0xff1e1e26, 0xff34343f };

    /** The border's width, in pixels. */
    constexpr float kBorderWidth = 1.0f;
}
