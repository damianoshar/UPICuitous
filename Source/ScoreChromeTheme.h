#pragma once

//==============================================================================
// R5.18 (the review's R055): the score canvas's chrome.
//
// The score canvas draws its own furniture over the piece: the playhead, the
// workspace's mark, the centre scrub line, the plate under the canvas's
// labels and the two hint lines. The renderer used to write the six colours
// again:
//
//     g.setColour (juce::Colour (0x5042506a));   // the scrub line
//     g.setColour (juce::Colour (0xcc0e0e14));   // the label's plate
//     g.setColour (juce::Colour (0xffff375f));   // the playhead
//     g.setColour (juce::Colour (0xff30d158));   // the workspace's mark
//     drawHintRight (hint, 11.0f, juce::Colour (0xff9a9aa5), ...);
//     drawHintRight (help, 10.0f, juce::Colour (0xff6f7080), ...);
//
// This header is that chrome: the six roles. R5.12 moved the card's look,
// R5.14 the canvases', R5.15 the lists', R5.16 the score's grid and R5.17
// the score's zones; this is the score's own overlay.
//
// R5.21 moved the values: they live in the theme registry
// (`Source/ThemeRegistry.h`), one value set per theme, and this header is
// the door into the active theme's chrome roles.
//
// It holds no widget and no document, and it is free of JUCE: the colours are
// ARGB values, so the chrome can be checked without a window.
//
// The rest of the score's palette - the grid, the zones, the guides and the
// gesture - has a door of its own. The arcs' colours are the waves' data,
// not the theme's.
//==============================================================================

#include "ThemeRegistry.h"

namespace upic::score_chrome_theme
{
    /** The score canvas's chrome: the active theme's chrome roles. */
    using Look = ScoreChromeLook;

    /** The score canvas's chrome, as the active theme holds it.

        The roles are the members of `Look`: the playhead, the workspace's
        mark, the centre scrub line, the plate under the labels and the two
        hint lines. */
    inline const Look& look()
    {
        return theme_registry::active().chrome;
    }
}
