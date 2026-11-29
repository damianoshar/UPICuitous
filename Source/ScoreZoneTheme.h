#pragma once

//==============================================================================
// R5.17 (the review's R055): the sieve zones' look.
//
// The score canvas draws its sieve zones - the translucent magnetic regions -
// with four colours: the fill, the border, the selected zone's border and the
// zone's label. The renderer used to write them again:
//
//     g.setColour (juce::Colour (0x2a5ac8fa));
//     g.fillRect (rect);
//     g.setColour (z.id == s.selectedZone ? juce::Colour (0xff8ad4ff)
//                                         : juce::Colour (0x805ac8fa));
//     g.drawRect (rect, z.id == s.selectedZone ? 2.0f : 1.0f);
//     ...
//     overlay.push_back({ lab, 10.0f, juce::Colour (0xffb8e0ff), ... });
//
// This header is that look: the four roles. R5.12 moved the card's look,
// R5.14 the canvases', R5.15 the lists' and R5.16 the score's grid; this is
// the score's zones.
//
// R5.21 moved the values: they live in the theme registry
// (`Source/ThemeRegistry.h`), one value set per theme, and this header is
// the door into the active theme's zone roles.
//
// It holds no widget and no document, and it is free of JUCE: the colours are
// ARGB values, so the zones can be checked without a window.
//
// The rest of the score's palette - the grid, the chrome, the guides and the
// gesture - has a door of its own.
//==============================================================================

#include "ThemeRegistry.h"

namespace upic::score_zone_theme
{
    /** The sieve zones' look: the active theme's zone roles. */
    using Look = ScoreZoneLook;

    /** The sieve zones' look, as the active theme holds it.

        The roles are the members of `Look`: the zone's translucent fill, its
        border, the selected zone's border and the zone's label. */
    inline const Look& look()
    {
        return theme_registry::active().zones;
    }
}
