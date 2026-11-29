#pragma once

//==============================================================================
// R5.20 (the review's R055): the score canvas's gesture.
//
// The score canvas draws what the pointer is doing: the freehand stroke in
// progress, the rubber band of the line in progress, the rubber rectangle of
// the zone in progress and the selection marquee. The renderer used to write
// the colours again:
//
//     g.setColour (juce::Colours::white.withAlpha (0.9f));   // the stroke
//     g.setColour (juce::Colours::white.withAlpha (0.7f));   // the band
//     g.setColour (juce::Colours::white.withAlpha (0.5f));   // the rectangle
//     g.setColour (juce::Colour (0x30ffffff));               // the marquee
//     g.setColour (juce::Colour (0xff8ab0ff));               // its frame
//
// This header is that look: the three roles. R5.12 moved the card's look,
// R5.14 the canvases', R5.15 the lists', R5.16 the score's grid, R5.17 the
// score's zones, R5.18 the score's chrome and R5.19 the score's guides;
// this is the score's gesture - the last of its palette.
//
// R5.21 moved the values: they live in the theme registry
// (`Source/ThemeRegistry.h`), one value set per theme, and this header is
// the door into the active theme's gesture roles.
//
// It holds no widget and no document, and it is free of JUCE: the colours are
// ARGB values, so the gesture can be checked without a window.
//
// The ink's opacities stay with the renderer: the stroke is the strongest,
// the rubber band is fainter and the rubber rectangle fainter still, and those
// three numbers are the gesture's own meaning, not a colour.
//
// The arcs' colours are the waves' data, not the theme's.
//==============================================================================

#include "ThemeRegistry.h"

namespace upic::score_gesture_theme
{
    /** The score canvas's gesture: the active theme's gesture roles. */
    using Look = ScoreGestureLook;

    /** The score canvas's gesture, as the active theme holds it.

        The roles are the members of `Look`: the gesture's ink, the selection
        marquee's fill and its frame. */
    inline const Look& look()
    {
        return theme_registry::active().gesture;
    }
}
