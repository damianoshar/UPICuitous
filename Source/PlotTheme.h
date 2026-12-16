#pragma once

//==============================================================================
// R5.26 (the review's R055), P8: the app's small plots and editors.
//
// The app draws a handful of small plots - the mixer channel's gain curve,
// the amplitude table's transfer plot, the frequency table's plot, the
// performance view's trajectory, the sequence panel's path, the wave editor
// and the envelope editor - and each of them wrote its own colours down:
//
//     g.setColour (juce::Colour (0xff2a2a36));   // the plot's grid lines
//     g.setColour (juce::Colour (0xff8a8a99));   // the editors' heading
//     g.setColour (juce::Colour (0xffffd166));   // the editors' handles
//
// The values were the same in more than one file, so they could drift, and
// they were written at the call site, so no theme could change them.
//
// This header is that look: the roles a small plot is painted with. R5.21
// moved the values into the theme registry (`Source/ThemeRegistry.h`), one
// value set per theme, and this header is the door into the active theme's
// plot roles.
//
// It holds no widget and no document, and it is free of JUCE: the colours
// are ARGB values, so a plot's look can be checked without a window.
//
// What stays with the plots' owners: the curves' own colours (a channel's
// or an arc's is the piece's data), the geometry, and the captions' wording.
//==============================================================================

#include "ThemeRegistry.h"

namespace upic::plot_theme
{
    /** The plots' look: the active theme's plot roles. */
    using Look = PlotLook;

    /** The plots' look, as the active theme holds it.

        The roles are the members of `Look`: `gridLine` (the plot's own grid
        lines), `curve` (the curve the plot traces) and `curveFaint` (the
        same curve, translucent), `reference` (the faint reference line),
        `diagonal` (the transfer plot's identity diagonal), `heading` (the
        editors' heading), `caption`
        (the editors' caption), `captionRange` (a caption that names a
        range), `captionWarning` (a caption that warns), `handle` (the
        editors' handles), `playhead` (the playhead and the selected point),
        `sampleInside` and `sampleOutside` (the material either side of its
        trim), `zeroLine` (the wave editor's zero line) and `empty` (the
        "nothing here" text). */
    inline const Look& look()
    {
        return theme_registry::active().plot;
    }
}
