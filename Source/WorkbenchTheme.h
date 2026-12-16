#pragma once

//==============================================================================
// R5.26 (the review's R055), P8: the Guerrero workbench.
//
// The workbench is a dialog inside the app, so it wears the app's look. It
// wrote its own colours down, at the call site, in one file:
//
//     g.fillAll (juce::Colour (0xdd0e0e12));                 // its backdrop
//     g.setColour (juce::Colour (0xff121218));               // its canvases
//     g.setColour (juce::Colour (0xff8fd0a0));               // its curves
//     static const juce::Colour colours[3] = { ... };        // its palette
//
// This header is that look: the workbench's roles and its palette. R5.21
// moved the values into the theme registry (`Source/ThemeRegistry.h`), one
// value set per theme, and this header is the door into the active theme's
// workbench roles.
//
// It holds no widget and no document, and it is free of JUCE: the colours
// are ARGB values, so the workbench's look can be checked without a window.
//
// What stays with the workbench: the geometry, the rows' wording and the
// composition's own numbers.
//==============================================================================

#include "ThemeRegistry.h"

namespace upic::workbench_theme
{
    /** The workbench's look: the active theme's workbench roles. */
    using Look = WorkbenchLook;

    /** The workbench's look, as the active theme holds it.

        The roles are the members of `Look`: `backdrop` (the workbench's own
        surface), `panelFill` and `panelBorder` (the panel inside it),
        `canvasFill` and `canvasBorder` (the canvases inside the panel),
        `gridLine` (the lane lines and the event roll's floor), `rest` (the
        rests on the floor), `title`, `body`, `placeholder` and `error` (its
        four text levels) and `series` (the palette its curves, lanes and
        mass lines are painted with). */
    inline const Look& look()
    {
        return theme_registry::active().workbench;
    }

    /** The workbench's series palette: the colours its curves, lanes and
        mass lines are painted with, chosen by index.

        The palette is six colours long and the callers index it. */
    inline const SeriesLook& series()
    {
        return theme_registry::active().workbench.series;
    }
}
