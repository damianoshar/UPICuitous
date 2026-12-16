/*
    UPICuitous - the card layout engine (refactoring wave R1.1).

    This file is deliberately free of JUCE: it turns measured, design-unit
    card specifications into pixel rectangles. MainComponent builds the
    specifications from its live widgets (the adapter), applies the result
    with setBounds() and keeps every JUCE call. The engine never sees a
    juce::Component, a font or a Component's idea of "now".

    The arithmetic here is the arithmetic that used to sit inside
    MainComponent::resized(): same order, same spacing, same rounding, so
    the layout is unchanged.
*/

#pragma once

#include "LayoutRect.h"
#include "UiMetrics.h"

#include <cstddef>
#include <vector>

namespace upic::layout
{
    /** The card layout's view of the shared design-unit roles. */
    struct LayoutMetrics
    {
        // The knob's own cell metrics (upic::Knob::kCell*). The adapter
        // copies them so the engine needs no Knob header.
        int knobCellWidth = 0;
        int knobCellHeight = 0;
        int knobCellCaptionH = 0;
        int knobCellPillH = 0;
        int knobCellGap = 0;

        // The shared table's values (Source/UiMetrics.h). This struct is the
        // card engine's view of them, not a second table: the adapter may
        // override the live knob metrics, but the design roles come from
        // one place.
        int cardPadX = upic::ui_metrics::cardPaddingX;
        int cardPadY = upic::ui_metrics::cardPaddingY;
        int cardGap = upic::ui_metrics::rowGap;
        int cardHeaderH = upic::ui_metrics::cardHeader;
        int cardCellGap = upic::ui_metrics::cellGap;
        int cardRowGap = upic::ui_metrics::cellRowGap;
        int cardControlH = upic::ui_metrics::controlRow;
        int inlineGapDp = upic::ui_metrics::inlineGap;

        // The permanent strip's design rules (dp).
        int stripRowH = upic::ui_metrics::permanentStrip;
        int stripGroupGap = upic::ui_metrics::rowGap;
        int stripPad = upic::ui_metrics::stripPad;
    };

    /** One cell of a card, with every text measurement already resolved. */
    struct CellSpecification
    {
        int labelWidthDp = 0;        // the caption's reserved width
        int widthDp = 0;             // the control's natural width
        int minSliceDp = 0;          // a flex cell's minimum
        int statusTextWidthDp = 0;   // a flex cell's own text (status line)
        int captionWidthDp = 0;      // a knob's caption text

        bool hasLabel = false, hasComp = false;
        bool flex = false;
        bool knob = false;
        bool inlineLabel = false;
        bool newLine = false;
        bool topAlign = false;
        bool spansRows = false;
    };

    /** One card: its cells and its header measurement. */
    struct CardSpecification
    {
        std::vector<CellSpecification> items;
        bool hasHeader = false;
        int headerWidthDp = 0;
        // Cards in a different band start a new row, so every band's first
        // card is snapped to the layout's left edge.
        int band = 0;
    };

    /** Everything the engine needs besides the specifications. */
    struct CardLayoutConstraints
    {
        Rect area;
        float scale = 1.0f;
        LayoutMetrics metrics;

        // The snap-UI mode: every card is measured at its natural default
        // size. A card that does not fit the area's width or height is not
        // shrunk: it becomes a compact chip whose own 3-dot gives access to
        // its controls.
        bool snap = false;
        // The per-group 3-dot's width, in design units (snap mode).
        int overflowWidth = 0;
    };

    /** One placed cell. Indices refer to the card's item list. */
    struct CellPlacement
    {
        int item = -1;
        Rect label, comp;
        bool hasLabel = false, hasComp = false;
        bool hideLabel = false;   // a knob draws its caption instead
        bool ownsBody = false;    // a flex cell takes the card's whole body
    };

    /** One placed card. */
    struct CardPlacement
    {
        int card = -1;            // index into the specification list
        Rect bounds;
        Rect header;
        bool hasHeader = false;
        std::vector<CellPlacement> cells;
    };

    /** One group that could not be shown at its default size (snap mode). The
        chip is the group's compact access point: its header plus its own
        3-dot, or the 3-dot alone when even that does not fit. The group's
        controls are not placed by the engine; the caller hides them until the
        group's own 3-dot opens its overflow panel. */
    struct CompactCardPlacement
    {
        int card = -1;
        Rect bounds;    // the chip, in the layout's coordinates
        Rect overflow;  // the group's 3-dot inside the chip
    };

    struct CardLayoutResult
    {
        int rows = 0;
        int height = 0;
        std::vector<CardPlacement> cards;
        // Snap mode only: the per-group compact chips, in layout order.
        std::vector<CompactCardPlacement> compactCards;
    };

    /** Lay the cards out in rows, measuring and placing them. */
    CardLayoutResult layoutCards (const std::vector<CardSpecification>& cards,
                                  const CardLayoutConstraints& constraints);

    /** One line segment of the permanent strip (a group may wrap). */
    struct StripSegment
    {
        Rect bounds;
    };

    struct StripCardPlacement
    {
        int card = -1;
        std::vector<StripSegment> segments;
        std::vector<CellPlacement> cells;
    };

    struct StripLayoutResult
    {
        int rows = 0;
        int rowHeight = 0;
        int height = 0;
        std::vector<StripCardPlacement> cards;
    };

    /** Lay the permanent strip out: compact rows, no cards. */
    StripLayoutResult layoutStrip (const std::vector<CardSpecification>& cards,
                                   const CardLayoutConstraints& constraints);

    /** One row's fixed-size overflow decision (the snap-UI mode). Widths and
        gap are design units. The 3-dot reserves its own width when at least
        one item does not fit; an item that does not fit is hidden, never
        shrunk. `overflowX` is -1 when nothing is hidden, so the caller can
        keep today's layout exactly when everything fits. */
    struct RowOverflowResult
    {
        std::vector<int> visible;   // indices into the widths, in order
        std::vector<int> hidden;
        int overflowX = -1;
        int overflowWidth = 0;
        int usedWidth = 0;
    };

    RowOverflowResult solveRowOverflow (int availableWidth,
                                        const std::vector<int>& widths,
                                        int gap, int overflowWidth);
}
