#pragma once

//==============================================================================
// R5.17 (the review's R055): the sieve zones' look.
//
// The score canvas draws its sieve zones - the translucent magnetic regions -
// with four colours: the fill, the border, the selected zone's border and the
// zone's label. The renderer wrote them again:
//
//     g.setColour (juce::Colour (0x2a5ac8fa));
//     g.fillRect (rect);
//     g.setColour (z.id == s.selectedZone ? juce::Colour (0xff8ad4ff)
//                                         : juce::Colour (0x805ac8fa));
//     g.drawRect (rect, z.id == s.selectedZone ? 2.0f : 1.0f);
//     ...
//     overlay.push_back({ lab, 10.0f, juce::Colour (0xffb8e0ff), ... });
//
// This header is that look: the four roles, written down once. R5.12 moved
// the card's look, R5.14 the canvases', R5.15 the lists' and R5.16 the
// score's grid; this is the score's zones.
//
// It holds no widget and no document, and it is free of JUCE: the colours are
// ARGB values, so the zones can be checked without a window.
//
// The rest of the score's palette - the arcs' selection, the sample layer's
// overlays, the playhead, the workspace's mark, the gesture and the hints -
// is still the renderer's.
//==============================================================================

#include <cstdint>

namespace upic::score_zone_theme
{
    /** The zone's translucent fill. */
    constexpr std::uint32_t kFill = 0x2a5ac8fa;

    /** The zone's border. */
    constexpr std::uint32_t kBorder = 0x805ac8fa;

    /** The selected zone's border: a brighter frame, twice as thick. */
    constexpr std::uint32_t kBorderSelected = 0xff8ad4ff;

    /** The zone's label. */
    constexpr std::uint32_t kLabel = 0xffb8e0ff;
}
