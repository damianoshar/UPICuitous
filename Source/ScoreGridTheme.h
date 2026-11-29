#pragma once

//==============================================================================
// R5.16 (the review's R055): the score's grid.
//
// The score canvas draws its grid with five colours: the time lines, the
// faint pitch lines, the strong pitch lines, the reference line and the
// labels. The renderer used to write them again in each branch:
//
//     g.setColour (juce::Colour (0xff2a2a35));   // the time lines
//     g.setColour (juce::Colour (0xff26262f));   // the faint lines
//     g.setColour (juce::Colour (0xff3a3a4d));   // the strong lines
//     g.setColour (juce::Colour (0xffff9f0a));   // A440 / Ref
//     g.setColour (juce::Colour (0xff8a8a99));   // the labels
//
// This header is that grid: the five roles. R5.12 moved the card's look,
// R5.14 the canvases' and R5.15 the lists'; this is the first slice of the
// score's palette (the review's R055).
//
// R5.21 moved the values: they live in the theme registry
// (`Source/ThemeRegistry.h`), one value set per theme, and this header is
// the door into the active theme's grid roles.
//
// It holds no widget and no document, and it is free of JUCE: the colours are
// ARGB values, so the grid can be checked without a window.
//
// The rest of the score's palette - the zones, the chrome, the guides and the
// gesture - has a door of its own. The arc colours are the waves' data, not
// the theme's.
//==============================================================================

#include "ThemeRegistry.h"

namespace upic::score_grid_theme
{
    /** The score grid's look: the active theme's grid roles. */
    using Look = ScoreGridLook;

    /** The score grid's look, as the active theme holds it.

        The roles are the members of `Look`: the time grid's lines, the faint
        pitch lines, the strong pitch lines, the reference line and the
        labels. */
    inline const Look& look()
    {
        return theme_registry::active().grid;
    }
}
