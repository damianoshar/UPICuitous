#pragma once

//==============================================================================
// R5.13 (the review's R053): the curve plot's mapping.
//
// Five curve editors and the envelope inspector all map the same unit square
// onto a plot: x across, and y up from the plot's bottom. They all wrote the
// arithmetic again:
//
//     x = plot.x + clamp01 (n) * plot.width
//     y = plot.bottom - clamp01 (v) * plot.height
//
// and the inverse for a finger or a mouse:
//
//     n = clamp01 ((px - plot.x) / max (1, plot.width))
//     v = clamp01 ((plot.bottom - py) / max (1, plot.height))
//
// The amplitude tables and the frequency table also share the freehand rule:
// one sample per three pixels across, so a stroke stays a compact table.
//
// This header is that mapping: the unit square, its inverse, and the freehand
// step. The editors keep their own plotting domains - the frequency table is
// logarithmic, the sequence and the performance view use page lanes - but the
// pixel mapping is common.
//
// It holds no widget and no document, and it is free of JUCE: a plot is four
// numbers and the mapping is arithmetic, so it can be checked without a
// window.
//==============================================================================

#include <algorithm>
#include <cmath>

namespace upic::curve_plot
{
    /** One plot's pixel rectangle. */
    struct Plot
    {
        float x = 0.0f;
        float y = 0.0f;
        float width = 0.0f;
        float height = 0.0f;
    };

    /** The freehand rule's spacing, in pixels. */
    constexpr float kFreehandPx = 3.0f;

    /** A normalized position, kept on the unit square. */
    inline float clamp01 (float v) noexcept
    {
        return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v);
    }

    /** The pixel x of a normalized position across the plot. */
    inline float xFor (const Plot& p, float n) noexcept
    {
        return p.x + clamp01 (n) * p.width;
    }

    /** The pixel y of a normalized value up from the plot's bottom. */
    inline float yFor (const Plot& p, float v) noexcept
    {
        return p.y + p.height - clamp01 (v) * p.height;
    }

    /** The normalized position across the plot of a pixel x. */
    inline float normX (const Plot& p, float px) noexcept
    {
        return clamp01 ((px - p.x) / std::max (1.0f, p.width));
    }

    /** The normalized value up from the plot's bottom of a pixel y. */
    inline float normY (const Plot& p, float py) noexcept
    {
        return clamp01 ((p.y + p.height - py) / std::max (1.0f, p.height));
    }

    /** The normalized position down from the plot's top of a pixel y. */
    inline float normYTop (const Plot& p, float py) noexcept
    {
        return clamp01 ((py - p.y) / std::max (1.0f, p.height));
    }

    /** The smallest normalized step the freehand rule records. */
    inline float freehandStep (const Plot& p) noexcept
    {
        return kFreehandPx / std::max (1.0f, p.width);
    }

    /** Whether a freehand sample has moved far enough across to be kept. */
    inline bool shouldAppend (const Plot& p, float lastX, float nextX) noexcept
    {
        return std::abs (nextX - lastX) >= freehandStep (p);
    }

    /** The normalized drag distance across the plot. */
    inline float deltaX (const Plot& p, float px, float fromPx) noexcept
    {
        return (px - fromPx) / p.width;
    }

    /** The normalized drag distance up the plot. */
    inline float deltaY (const Plot& p, float py, float fromPy) noexcept
    {
        return (fromPy - py) / p.height;
    }
}
