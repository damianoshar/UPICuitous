#pragma once

//==============================================================================
// R5.19 (the review's R055): the score canvas's guides.
//
// The score canvas draws the magnetic sieves' guides with three colours: the
// page's sieve's pitch guides, a zone's sieve's pitch guides and a zone's
// time grid. D7 adds the user's guide lines and the geometry snap marker as
// two more roles in the same look.
//
//     drawSievePitches (..., juce::Colour (0x2438bdf8));   // the page's sieve
//     drawSievePitches (..., juce::Colour (0x3048e0a0));   // the zone's sieve
//     g.setColour (juce::Colour (0x2848e0a0));             // the zone's grid
//
// This header is that look: the three roles. R5.12 moved the card's look,
// R5.14 the canvases', R5.15 the lists', R5.16 the score's grid, R5.17 the
// score's zones and R5.18 the score's chrome; this is the score's guides.
//
// R5.21 moved the values: they live in the theme registry
// (`Source/ThemeRegistry.h`), one value set per theme, and this header is
// the door into the active theme's guide roles.
//
// It holds no widget and no document, and it is free of JUCE: the colours are
// ARGB values, so the guides can be checked without a window.
//
// The rest of the score's palette - the grid, the zones, the chrome and the
// gesture - has a door of its own.
//==============================================================================

#include "ThemeRegistry.h"

namespace upic::score_guide_theme
{
    /** The score canvas's guides: the active theme's guide roles. */
    using Look = ScoreGuideLook;

    /** The score canvas's guides, as the active theme holds it.

        The roles are the members of `Look`: the page's sieve's pitch guides,
        a zone's sieve's pitch guides, a zone's time grid, the user guide
        lines and the geometry snap marker. */
    inline const Look& look()
    {
        return theme_registry::active().guides;
    }
}
