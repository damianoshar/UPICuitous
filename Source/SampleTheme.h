#pragma once

//==============================================================================
// R5.26 (the review's R055), P8: the sample-extraction panel.
//
// The panel that extracts a cycle out of a sample wrote its four colours
// down at the call site:
//
//     g.fillAll (juce::Colour (0xff20202a));                       // the panel
//     g.setColour (juce::Colour (0xff2c2c38));                     // the plot
//     g.setColour (juce::Colour (0xff5ac8fa).withAlpha (0.18f));   // the band
//     g.setColour (juce::Colour (0xff9a9aa5));                     // the trace
//
// This header is that look: the panel's four roles. R5.21 moved the values
// into the theme registry (`Source/ThemeRegistry.h`), one value set per
// theme, and this header is the door into the active theme's sample roles.
//
// It holds no widget and no document, and it is free of JUCE: the colours
// are ARGB values, so the panel's look can be checked without a window.
//
// What stays with the panel: the geometry, the detected cycle's numbers and
// the wording.
//==============================================================================

#include "ThemeRegistry.h"

namespace upic::sample_theme
{
    /** The sample panel's look: the active theme's sample roles. */
    using Look = SampleLook;

    /** The sample panel's look, as the active theme holds it.

        The roles are the members of `Look`: `panelFill` (the panel's own
        surface), `plotFill` (the plot inside it), `cycleBand` (the detected
        cycle's band) and `trace` (the material's waveform). */
    inline const Look& look()
    {
        return theme_registry::active().sample;
    }
}
