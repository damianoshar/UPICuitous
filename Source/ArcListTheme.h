#pragma once

//==============================================================================
// R5.25 (the review's R055): the arc list's palette.
//
// The arc list is the score's inventory: the panel on the right that says
// what the score holds - a group header per kind of arc, then a row per arc
// with its pitch range, its time span, its page and its frequency space.
//
// It draws everything by hand, and it wrote its colours down as literals:
// the panel's frame, the column header, the selected row's fill, the rows'
// titles and their columns, and the two per-arc controls (the Rev box and
// the mode box).
//
// This header is that palette: the roles the arc list paints in. R5.21 moved
// the values into the theme registry (`Source/ThemeRegistry.h`), one value
// set per theme, and this header is the door into the active theme's arc
// list roles.
//
// It holds no widget and no document, and it is free of JUCE: the colours are
// ARGB values, so the palette can be checked without a window.
//
// What stays with the arc list: the layout (the columns' widths, the row
// heights, the header's titles and the padding), the group's own accent (the
// groups' colours are the kinds' data, as the arcs' palette is the waves'
// data) and the rows' wording.
//==============================================================================

#include "ThemeRegistry.h"

namespace upic::arc_list_theme
{
    /** The arc list's palette: the active theme's arc list roles. */
    using Look = ArcListLook;

    /** The arc list's palette, as the active theme holds it.

        The roles are the members of `Look`: `frame`, `header`,
        `selectedRow`, `rowTitle`, `rowTitleSelected`, `rowColumn`,
        `rowColumnSelected`, and the two per-arc controls - `rev` (the Rev
        box) and `mode` (the mode box). */
    inline const Look& look()
    {
        return theme_registry::active().arcList;
    }
}
