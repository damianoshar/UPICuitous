#pragma once

//==============================================================================
// R5.18 (the review's R055): the score canvas's chrome.
//
// The score canvas draws its own furniture over the piece: the playhead, the
// workspace's mark, the centre scrub line, the plate under the canvas's
// labels and the two hint lines. The renderer wrote the six colours again:
//
//     g.setColour (juce::Colour (0x5042506a));   // the scrub line
//     g.setColour (juce::Colour (0xcc0e0e14));   // the label's plate
//     g.setColour (juce::Colour (0xffff375f));   // the playhead
//     g.setColour (juce::Colour (0xff30d158));   // the workspace's mark
//     drawHintRight (hint, 11.0f, juce::Colour (0xff9a9aa5), ...);
//     drawHintRight (help, 10.0f, juce::Colour (0xff6f7080), ...);
//
// This header is that chrome: the six roles, written down once. R5.12 moved
// the card's look, R5.14 the canvases', R5.15 the lists', R5.16 the score's
// grid and R5.17 the score's zones; this is the score's own overlay.
//
// It holds no widget and no document, and it is free of JUCE: the colours are
// ARGB values, so the chrome can be checked without a window.
//
// The rest of the score's palette - the sieve's pitch guides, the in-progress
// gesture, the marquee and the arcs' own colours - is still the renderer's.
// The arcs' colours are the waves' data, not the theme's.
//==============================================================================

#include <cstdint>

namespace upic::score_chrome_theme
{
    /** The playhead: its line and its triangle. */
    constexpr std::uint32_t kPlayhead = 0xffff375f;

    /** The workspace's mark: the canvas's frame and its caption. */
    constexpr std::uint32_t kWorkspaceMark = 0xff30d158;

    /** The centre scrub line: the grip that moves the playhead. */
    constexpr std::uint32_t kScrubGrip = 0x5042506a;

    /** The plate under the canvas's labels, so they stay readable. */
    constexpr std::uint32_t kLabelPlate = 0xcc0e0e14;

    /** The hint line. */
    constexpr std::uint32_t kHint = 0xff9a9aa5;

    /** The second hint line. */
    constexpr std::uint32_t kHintSub = 0xff6f7080;
}
