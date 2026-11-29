#pragma once

//==============================================================================
// R5.15 (the review's R055): the lists' look.
//
// Three list-based cards draw the same list: the amplitude tables' bank, the
// mixer's channel list and the arc-group panel's list. Each wrote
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
// row's fill and the border's width, written down once. R5.12 moved the
// card's look (`Source/CardTheme.h`) and R5.14 the canvases'
// (`Source/CanvasTheme.h`); this is the lists'.
//
// It holds no widget and no document, and it is free of JUCE: the colours are
// ARGB values and the width is a number, so the look can be checked without a
// window.
//
// The rows are not the look: the row height, the colour chip, the row's inset
// and the text stay with the panels. The text's colour moves with the
// typography, not with the list's surface.
//==============================================================================

#include <cstdint>

namespace upic::list_theme
{
    /** The list's surface. */
    constexpr std::uint32_t kFill = 0xff14141a;

    /** The list's border. */
    constexpr std::uint32_t kBorder = 0xff34343f;

    /** The selected row's fill. */
    constexpr std::uint32_t kSelectedRow = 0xff2c3e58;

    /** The border's width, in pixels. */
    constexpr int kBorderWidth = 1;
}
