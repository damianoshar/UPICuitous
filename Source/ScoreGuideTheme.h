#pragma once

//==============================================================================
// R5.19 (the review's R055): the score canvas's guides.
//
// The magnetic sieves are visible on the canvas: the page's own sieve draws
// the pitches it lets through, and a zone draws its own sieve's pitches and
// its own time grid inside itself. The renderer wrote the three colours
// again:
//
//     drawSievePitches (..., juce::Colour (0x2438bdf8));   // the page's sieve
//     drawSievePitches (..., juce::Colour (0x3048e0a0));   // the zone's sieve
//     g.setColour (juce::Colour (0x2848e0a0));             // the zone's grid
//
// This header is that look: the three roles, written down once. R5.12 moved
// the card's look, R5.14 the canvases', R5.15 the lists', R5.16 the score's
// grid, R5.17 the score's zones, R5.18 the score's chrome; this is the score's
// guides.
//
// It holds no widget and no document, and it is free of JUCE: the colours are
// ARGB values, so the guides can be checked without a window.
//
// The rest of the score's palette - the in-progress gesture and the marquee -
// is still the renderer's.
//==============================================================================

#include <cstdint>

namespace upic::score_guide_theme
{
    /** The page's sieve: the pitches it lets through, as faint guides. */
    constexpr std::uint32_t kSieveGuide = 0x2438bdf8;

    /** A zone's sieve: the pitches it lets through, inside the zone. */
    constexpr std::uint32_t kZoneSieveGuide = 0x3048e0a0;

    /** A zone's time grid: the divisions it snaps to, inside the zone. */
    constexpr std::uint32_t kZoneTimeGrid = 0x2848e0a0;
}
