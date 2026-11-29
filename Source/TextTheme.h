#pragma once

//==============================================================================
// R5.24 (the review's R055): the app's text.
//
// The app writes its text colours down as literals, over and over: the
// toolbar's labels are white, the panels' labels are 0xffc9c9d4, the hints
// are 0xff7a7a86, the status line is 0xff9a9aa5, and the three lists draw
// their rows' text in 0xffd0d0d8.
//
// This header is that text: the levels the labels and the drawn text are
// painted in. R5.21 moved the values into the theme registry
// (`Source/ThemeRegistry.h`), one value set per theme, and this header is the
// door into the active theme's text roles.
//
// It holds no widget and no document, and it is free of JUCE: the colours are
// ARGB values, so the text can be checked without a window.
//
// What stays with the text's owners: the fonts (they are sizes that scale,
// and the look and feel owns them), the labels' wording and the drawn text's
// position. The outliers stay where they are too: the OSC status label's
// 0xff9a9aa6 is one step from the hint level, the MIDI and OSC section
// labels wear their own accents, the wave shape buttons' captions are white
// on the wave's own colour, and the arc list has a palette of its own.
//==============================================================================

#include "ThemeRegistry.h"

namespace upic::text_theme
{
    /** The app's text: the active theme's text levels. */
    using Look = TextLook;

    /** The app's text, as the active theme holds it.

        The levels are the members of `Look`: `strong` (the window's own
        labels), `secondary` (the panels' labels), `row` (the lists' row
        text), `hint` (the status line) and `dim` (the hints). */
    inline const Look& look()
    {
        return theme_registry::active().text;
    }
}
