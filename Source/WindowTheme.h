#pragma once

//==============================================================================
// R5.26 (the review's R055), P8: the window's backdrop.
//
// The whole window is painted in one colour, and it was written down in
// `Source/UpicTheme.h` - outside the theme registry, so no theme could
// change it:
//
//     inline juce::Colour uiBackground() { return juce::Colour (0xff131720); }
//
// This header is that colour's role. R5.21 moved the values into the theme
// registry (`Source/ThemeRegistry.h`), one value set per theme, and this
// header is the door into the active theme's window roles.
//
// It holds no widget and no document, and it is free of JUCE: the colour is
// an ARGB value, so the window's look can be checked without a window.
//
// What stays in `Source/UpicTheme.h`: the arcs' palette. Those colours are
// the piece's data - an arc keeps its colour in the piece - and the
// registry says so too.
//==============================================================================

#include "ThemeRegistry.h"

namespace upic::window_theme
{
    /** The window's look: the active theme's window roles. */
    using Look = WindowLook;

    /** The window's look, as the active theme holds it.

        The roles are the members of `Look`: `backdrop` - the colour the
        whole window is painted in - and `splitter` - the workspace's
        divider. */
    inline const Look& look()
    {
        return theme_registry::active().window;
    }
}
