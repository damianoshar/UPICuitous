#pragma once

//==============================================================================
// R5.16 (the review's R055): the score's grid.
//
// The score canvas draws its grid with five colours: the time lines, the
// faint pitch lines, the strong pitch lines, the reference line and the
// labels. The renderer wrote them again in each branch:
//
//     g.setColour (juce::Colour (0xff2a2a35));   // the time lines
//     g.setColour (juce::Colour (0xff26262f));   // the faint lines
//     g.setColour (juce::Colour (0xff3a3a4d));   // the strong lines
//     g.setColour (juce::Colour (0xffff9f0a));   // A440 / Ref
//     g.setColour (juce::Colour (0xff8a8a99));   // the labels
//
// This header is that grid: the five roles, written down once. R5.12 moved
// the card's look, R5.14 the canvases' and R5.15 the lists'; this is the
// first slice of the score's palette (the review's R055).
//
// It holds no widget and no document, and it is free of JUCE: the colours are
// ARGB values, so the grid can be checked without a window.
//
// The rest of the score's palette - the zones, the arcs' selection, the
// sample layer's overlays, the playhead, the gesture and the hints - is still
// the renderer's. The arc colours are the waves' data, not the theme's.
//==============================================================================

#include <cstdint>

namespace upic::score_grid_theme
{
    /** The time grid's lines. */
    constexpr std::uint32_t kGrid = 0xff2a2a35;

    /** The faint pitch lines: the half-octaves and the non-C lines. */
    constexpr std::uint32_t kFaintLine = 0xff26262f;

    /** The strong pitch lines: the Cs and the ratio lines. */
    constexpr std::uint32_t kStrongLine = 0xff3a3a4d;

    /** The reference line: A440 on the osc layer, the Ref on the sample one. */
    constexpr std::uint32_t kReferenceLine = 0xffff9f0a;

    /** The grid's labels. */
    constexpr std::uint32_t kLabel = 0xff8a8a99;
}
