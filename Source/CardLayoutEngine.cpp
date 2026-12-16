/*
    UPICuitous - the card layout engine (refactoring wave R1.1).

    The arithmetic is a straight port of the layout that used to live inside
    MainComponent::resized(). It is kept expression-for-expression so the
    extraction cannot move a single pixel; the characterization suite in
    SelfTestLayout.cpp is the gate.
*/

#include "CardLayoutEngine.h"

#include <algorithm>
#include <cmath>

namespace upic::layout
{
    namespace
    {
        int scaled (int dp, float scale) noexcept
        {
            return (int) std::lround ((float) dp * scale);
        }

        int atLeast (int value, int minimum) noexcept
        {
            return value < minimum ? minimum : value;
        }

        int maxOf (int a, int b) noexcept { return a > b ? a : b; }
        int minOf (int a, int b) noexcept { return a < b ? a : b; }

        // A cell with its width resolved. The item index points back into the
        // card's specification list.
        struct CardCell
        {
            int item = -1;
            int widthDp = 0;
        };

        // The height a cell needs - the same rule every card pass uses.
        int cellHeight (const CellSpecification& item, float scale,
                        const LayoutMetrics& m) noexcept
        {
            const int captionH = atLeast (8, scaled (m.knobCellCaptionH, scale));
            const int ctrlH = atLeast (14, scaled (m.cardControlH, scale));
            if (item.flex) return ctrlH;
            if (item.knob) return atLeast (8, scaled (m.knobCellHeight, scale));
            return (item.hasLabel && ! item.inlineLabel ? captionH : 0) + ctrlH;
        }

        // A card's cells, measured and ordered: the plain controls keep their
        // order, then the knobs keep theirs.
        std::vector<CardCell> makeCells (const CardSpecification& card,
                                         const LayoutMetrics& m)
        {
            std::vector<CardCell> cells;
            cells.reserve (card.items.size());
            for (size_t i = 0; i < card.items.size(); ++i)
            {
                const auto& item = card.items[i];
                CardCell cell;
                cell.item = (int) i;
                if (item.flex)
                    cell.widthDp = maxOf (item.minSliceDp, item.statusTextWidthDp + 16);
                else if (item.knob)
                    cell.widthDp = maxOf (m.knobCellWidth, item.captionWidthDp);
                else if (item.inlineLabel)
                    cell.widthDp = item.labelWidthDp + m.inlineGapDp + item.widthDp;
                else
                    cell.widthDp = maxOf (item.widthDp, item.labelWidthDp + 4);
                cells.push_back (cell);
            }

            std::stable_partition (cells.begin(), cells.end(),
                                   [&card] (const CardCell& cell)
                                   {
                                       return ! card.items[(size_t) cell.item].knob;
                                   });
            return cells;
        }

        // A row of cells inside a card.
        struct CardLine
        {
            int width = 0, height = 0;
            std::vector<size_t> cells;
        };

        // A card whose knob spans the card's rows (the Pitch card): the knob
        // takes the right column, the other cells share the left one, and the
        // knob's disc is cut in half by the boundary between their rows.
        //
        // v1.36: the spanning cells can be a GROUP (the Sample card's four
        // knobs): they share the right column, side by side, and each one
        // spans the rows beside it.
        struct SpannerLayout
        {
            int index = -1;   // the first spanning cell
            int last = -1;    // the last cell of the spanning group
            int knobW = 0, knobH = 0, half = 0, bodyH = 0, leftW = 0;
            std::vector<CardLine> lines;
        };

        SpannerLayout layoutSpanner (const std::vector<CardCell>& cells,
                                     const std::vector<CellSpecification>& items,
                                     float scale, int maxW, int gap,
                                     const LayoutMetrics& m)
        {
            SpannerLayout out;
            for (size_t i = 0; i < cells.size(); ++i)
                if (items[(size_t) cells[i].item].spansRows)
                {
                    out.index = (int) i;
                    break;
                }
            if (out.index < 0)
                return out;

            const auto& sp = cells[(size_t) out.index];
            const int cellW = atLeast (8, scaled (sp.widthDp, scale));
            out.knobH = atLeast (8, scaled (m.knobCellHeight, scale));
            const int capH = atLeast (8, scaled (m.knobCellCaptionH, scale));
            const int pillH = atLeast (6, scaled (m.knobCellPillH, scale));
            const int knobGap = atLeast (1, scaled (m.knobCellGap, scale));
            const int side = maxOf (0, minOf (cellW,
                                              out.knobH - capH - pillH - 2 * knobGap));
            out.half = capH + knobGap + side / 2;   // the disc's middle

            // the group: the spanning cells that follow each other take the
            // right column together, so the column is as wide as all of them
            out.last = out.index;
            {
                int groupW = 0;
                for (size_t i = (size_t) out.index; i < cells.size(); ++i)
                {
                    if (! items[(size_t) cells[i].item].spansRows) break;
                    out.last = (int) i;
                    const int cw = atLeast (8, scaled (cells[i].widthDp, scale));
                    groupW += cw + (i > (size_t) out.index ? gap : 0);
                }
                out.knobW = groupW;
            }

            const int leftMax = atLeast (8, maxW - out.knobW - gap);
            CardLine cur;
            int curW = 0, curH = 0;
            auto closeLine = [&]
            {
                if (! cur.cells.empty())
                {
                    cur.width = curW;
                    cur.height = curH;
                    out.lines.push_back (cur);
                }
                cur = CardLine();
                curW = 0;
                curH = 0;
            };
            for (size_t i = 0; i < cells.size(); ++i)
            {
                // the spanning group is the right column - it is not part of
                // the left one
                if ((int) i >= out.index && (int) i <= out.last) continue;
                const auto& c = cells[i];
                const auto& item = items[(size_t) c.item];
                const int cw = atLeast (8, scaled (c.widthDp, scale));
                const int ch = cellHeight (item, scale, m);
                if (item.newLine && curW > 0) closeLine();
                if (curW > 0 && curW + gap + cw > leftMax) closeLine();
                curW += (curW > 0 ? gap : 0) + cw;
                curH = maxOf (curH, ch);
                cur.cells.push_back (i);
            }
            closeLine();

            // the first row reaches the knob's disc middle; the rows below
            // share what is left, so the knob bridges the boundary
            int used = 0;
            for (size_t li = 0; li < out.lines.size(); ++li)
            {
                auto& line = out.lines[li];
                int h = line.height;
                if (li == 0)
                    h = maxOf (h, out.half);
                else
                    h = maxOf (h, (out.knobH - used) / (int) (out.lines.size() - li));
                line.height = h;
                used += h;
                out.leftW = maxOf (out.leftW, line.width);
            }
            out.bodyH = maxOf (out.knobH, used);
            return out;
        }

        struct CardMetrics
        {
            int width = 0, height = 0;
        };

        CardMetrics cardMetrics (const CardSpecification& card, float scale,
                                 int maxW, const LayoutMetrics& m)
        {
            const int padX = atLeast (2, scaled (m.cardPadX, scale));
            const int padY = atLeast (1, scaled (m.cardPadY, scale));
            const int headerH = atLeast (8, scaled (m.cardHeaderH, scale));
            const int gap = atLeast (2, scaled (m.cardCellGap, scale));
            const int rowGap = atLeast (2, scaled (m.cardRowGap, scale));
            const int innerMax = atLeast (1, maxW - 2 * padX);

            const auto cells = makeCells (card, m);
            int lineW = 0, widest = 0, bodyH = 0, lineH = 0;

            const auto spanner = layoutSpanner (cells, card.items, scale,
                                                innerMax, gap, m);
            if (spanner.index >= 0)
            {
                const int headerPx = scaled (card.headerWidthDp, scale);
                CardMetrics out;
                out.width = minOf (maxW, maxOf (spanner.leftW + gap + spanner.knobW,
                                                headerPx) + 2 * padX);
                out.height = headerH + 2 * padY + spanner.bodyH;
                return out;
            }

            for (auto& c : cells)
            {
                const auto& item = card.items[(size_t) c.item];
                const int cw = atLeast (8, scaled (c.widthDp, scale));
                const int ch = cellHeight (item, scale, m);
                if (item.newLine && lineW > 0)
                {
                    widest = maxOf (widest, lineW);
                    bodyH += lineH + rowGap;
                    lineW = 0;
                    lineH = 0;
                }
                if (lineW > 0 && lineW + gap + cw > innerMax)
                {
                    widest = maxOf (widest, lineW);
                    bodyH += lineH + rowGap;
                    lineW = 0;
                    lineH = 0;
                }
                lineW += (lineW > 0 ? gap : 0) + cw;
                lineH = maxOf (lineH, ch);
            }
            widest = maxOf (widest, lineW);
            bodyH += lineH;

            const int headerPx = scaled (card.headerWidthDp, scale);
            CardMetrics out;
            out.width = minOf (maxW, maxOf (widest, headerPx) + 2 * padX);
            out.height = headerH + 2 * padY + bodyH;
            return out;
        }

        // One cell in the placement pass: where its line starts and how tall
        // the line is.
        struct PlacedCell
        {
            int item = -1;
            int x = 0, y = 0, w = 0, lineH = 0;
        };

        // The card's body: the rectangle under the header, inside the pads.
        Rect cardBody (Rect bounds, int padX, int padY, int headerH) noexcept
        {
            return { bounds.x + padX,
                     bounds.y + headerH + padY,
                     atLeast (0, bounds.w - 2 * padX),
                     atLeast (0, bounds.h - headerH - 2 * padY) };
        }

        void placeCardCells (const CardSpecification& card, Rect bounds,
                             float scale, const LayoutMetrics& m,
                             CardPlacement& out)
        {
            const int padX = atLeast (2, scaled (m.cardPadX, scale));
            const int padY = atLeast (1, scaled (m.cardPadY, scale));
            const int headerH = atLeast (8, scaled (m.cardHeaderH, scale));
            const int gap = atLeast (2, scaled (m.cardCellGap, scale));
            const int rowGap = atLeast (2, scaled (m.cardRowGap, scale));
            const int captionH = atLeast (8, scaled (m.knobCellCaptionH, scale));
            const int ctrlH = atLeast (14, scaled (m.cardControlH, scale));
            const int knobH = scaled (m.knobCellHeight, scale);

            if (card.hasHeader)
            {
                out.hasHeader = true;
                out.header = { bounds.x + padX, bounds.y + padY,
                               atLeast (8, bounds.w - 2 * padX),
                               atLeast (8, headerH) };
            }

            const Rect body = cardBody (bounds, padX, padY, headerH);
            const auto cells = makeCells (card, m);

            auto add = [&out] (int item) -> CellPlacement&
            {
                out.cells.push_back ({});
                out.cells.back().item = item;
                return out.cells.back();
            };

            // v1.34.4: the Pitch card's knob spans the card's rows - it takes
            // the right column and the other cells share the left one.
            //
            // v1.36: the spanning group (the Sample card's four knobs) takes
            // the right column together: each knob is as tall as the column
            // and spans the rows beside it.
            const auto spanner = layoutSpanner (cells, card.items, scale,
                                                body.w, gap, m);
            if (spanner.index >= 0)
            {
                int gx = body.getRight() - spanner.knobW;
                for (int i = spanner.index; i <= spanner.last; ++i)
                {
                    const auto& c = cells[(size_t) i];
                    const int cw = atLeast (8, scaled (c.widthDp, scale));
                    auto& p = add (c.item);
                    p.hasComp = card.items[(size_t) c.item].hasComp;
                    p.hideLabel = true;
                    p.comp = { gx, body.y, cw, minOf (spanner.knobH, body.h) };
                    gx += cw + gap;
                }

                // the left column: the rows are flush, so the knob bridges
                int rowY = body.y;
                for (const auto& line : spanner.lines)
                {
                    int x = body.x;

                    // v1.36: a row of equal cells is centred in its line (the
                    // Pitch card's buttons); a row whose cells differ in
                    // height shares their baseline instead (the Sample
                    // card's slot row: the captioned combos and the plain
                    // buttons).
                    const auto cellHeightOf = [&] (const CellSpecification& it) -> int
                    {
                        if (it.flex) return line.height;
                        if (it.inlineLabel) return ctrlH;
                        return (it.hasLabel ? captionH : 0) + ctrlH;
                    };
                    const int firstH = cellHeightOf (card.items[(size_t) cells[line.cells[0]].item]);
                    bool equalHeights = true;
                    for (auto ci : line.cells)
                        if (cellHeightOf (card.items[(size_t) cells[ci].item]) != firstH)
                        {
                            equalHeights = false;
                            break;
                        }

                    for (auto ci : line.cells)
                    {
                        const auto& c = cells[ci];
                        const auto& item = card.items[(size_t) c.item];
                        const int cw = minOf (atLeast (8, scaled (c.widthDp, scale)),
                                              atLeast (8, body.w - spanner.knobW - gap));
                        auto& p = add (c.item);
                        p.hasLabel = item.hasLabel;
                        p.hasComp = item.hasComp;
                        if (item.flex)
                        {
                            p.comp = { x, rowY, cw, line.height };
                        }
                        else if (item.inlineLabel)
                        {
                            const int gapPx = atLeast (2, scaled (m.inlineGapDp, scale));
                            const int lw = minOf (scaled (item.labelWidthDp, scale),
                                                  atLeast (0, cw - gapPx));
                            const int cy = equalHeights
                                ? rowY + (line.height - ctrlH) / 2
                                : rowY + line.height - ctrlH;
                            p.label = { x, cy, lw, ctrlH };
                            p.comp  = { x + lw + gapPx, cy,
                                        atLeast (1, cw - lw - gapPx), ctrlH };
                        }
                        else
                        {
                            const int capH = item.hasLabel ? captionH : 0;
                            const int cellH = capH + ctrlH;
                            const int cy = equalHeights
                                ? rowY + (line.height - cellH) / 2
                                : rowY + line.height - cellH;
                            p.label = { x, cy, cw, capH };
                            p.comp  = { x, cy + capH, cw, ctrlH };
                        }
                        x += cw + gap;
                    }
                    rowY += line.height;
                }
                return;
            }

            std::vector<PlacedCell> placed;
            size_t lineStart = 0;
            int x = body.x, y = body.y, lineH = 0;
            auto closeLine = [&]
            {
                for (size_t k = lineStart; k < placed.size(); ++k)
                    placed[k].lineH = lineH;
                y += lineH + rowGap;
                lineStart = placed.size();
                lineH = 0;
                x = body.x;
            };
            for (auto& c : cells)
            {
                const auto& item = card.items[(size_t) c.item];
                // v1.34.1: a narrowed card (the flex status) must not let its
                // cell hang over the card's edge; the cell follows the body.
                const int cw = minOf (atLeast (8, scaled (c.widthDp, scale)),
                                      atLeast (8, body.w));
                const int ch = cellHeight (item, scale, m);
                if (item.newLine && x > body.x)
                    closeLine();
                if (x > body.x && x + cw > body.getRight())
                    closeLine();
                placed.push_back ({ c.item, x, y, cw, ch });
                x += cw + gap;
                lineH = maxOf (lineH, ch);
            }
            closeLine();

            // v1.34.3: a card whose only cell is a knob centres it under the
            // header instead of hugging the left edge (Tempo, Acceleration).
            if (placed.size() == 1 && card.items[(size_t) placed[0].item].knob)
                placed[0].x = body.x + (body.w - placed[0].w) / 2;

            // then place everything against its line's bottom, so the
            // controls and value pills line up however tall the neighbour is
            for (auto& pc : placed)
            {
                const auto& item = card.items[(size_t) pc.item];
                const int bottom = pc.y + pc.lineH;
                auto& p = add (pc.item);
                p.hasLabel = item.hasLabel;
                p.hasComp = item.hasComp;

                if (item.flex)
                {
                    // v1.34.5: the status label owns the card's whole body -
                    // the measured cell can be narrower than the header.
                    p.ownsBody = true;
                    p.comp = { body.x, pc.y, body.w, pc.lineH };
                }
                else if (item.knob)
                {
                    p.hideLabel = true;
                    p.comp = { pc.x, bottom - knobH, pc.w, knobH };
                }
                else if (item.inlineLabel)
                {
                    const int gapPx = atLeast (2, scaled (m.inlineGapDp, scale));
                    const int lw = minOf (scaled (item.labelWidthDp, scale),
                                          atLeast (0, pc.w - gapPx));
                    const int cellY = item.topAlign ? pc.y : bottom - ctrlH;
                    p.label = { pc.x, cellY, lw, ctrlH };
                    p.comp  = { pc.x + lw + gapPx, cellY,
                                atLeast (1, pc.w - lw - gapPx), ctrlH };
                }
                else
                {
                    const int labelY = item.topAlign ? pc.y : bottom - ctrlH - captionH;
                    const int compY  = item.topAlign ? pc.y + captionH : bottom - ctrlH;
                    p.label = { pc.x, labelY, pc.w, captionH };
                    p.comp  = { pc.x, compY, pc.w, ctrlH };
                }
            }
        }
    } // namespace

    CardLayoutResult layoutCards (const std::vector<CardSpecification>& list,
                                  const CardLayoutConstraints& constraints)
    {
        const auto& m = constraints.metrics;
        const int gap = atLeast (2, scaled (m.cardGap, constraints.scale));
        const int areaW = constraints.area.w;
        const int ownW = atLeast (8, constraints.overflowWidth);
        const int chipH = atLeast (8, scaled (m.cardHeaderH, constraints.scale));

        CardLayoutResult out;
        // A window this narrow has no card room at all; laying anything out
        // would divide by a non-positive width.
        if (areaW <= 0 || constraints.area.h <= 0)
            return out;

        // Cards are measured at the window's width in both modes: a group that is
        // wider than the window wraps its own cells (the card resizes, the
        // cells keep their default sizes); it is not hidden for its width.
        const int measureW = areaW;

        struct Card
        {
            int index = -1;
            int w = 0, h = 0;
        };

        std::vector<Card> cards;
        cards.reserve (list.size());
        for (size_t i = 0; i < list.size(); ++i)
        {
            const auto metrics = cardMetrics (list[i], constraints.scale, measureW, m);
            cards.push_back ({ (int) i, metrics.width, metrics.height });
        }

        int y = constraints.area.y;
        int rows = 0;

        if (! constraints.snap)
        {
            // The ordinary layout, unchanged: every card keeps its width and
            // wraps into rows; nothing is hidden.
            std::vector<std::vector<size_t>> rowCards;
            std::vector<int> rowW, rowH;
            for (size_t i = 0; i < cards.size(); ++i)
            {
                const bool newBand = i > 0 && list[i].band != list[i - 1].band;
                if (rowCards.empty() || newBand
                    || rowW.back() + gap + cards[i].w > areaW)
                {
                    rowCards.push_back ({});
                    rowW.push_back (0);
                    rowH.push_back (0);
                }
                rowCards.back().push_back (i);
                rowW.back() += (rowCards.back().size() > 1 ? gap : 0) + cards[i].w;
                rowH.back() = maxOf (rowH.back(), cards[i].h);
            }

            for (size_t r = 0; r < rowCards.size(); ++r)
            {
                int x = constraints.area.x;
                for (auto k : rowCards[r])
                {
                    CardPlacement placed;
                    placed.card = cards[k].index;
                    placed.bounds = { x, y, cards[k].w, cards[k].h };
                    placeCardCells (list[(size_t) placed.card], placed.bounds,
                                    constraints.scale, m, placed);
                    out.cards.push_back (std::move (placed));
                    x += cards[k].w + gap;
                }
                y += rowH[r] + gap;
                ++rows;
            }

            out.rows = rows;
            out.height = maxOf (0, y - gap - constraints.area.y);
            return out;
        }

        // Snap mode: one 3-dot per band, and every band keeps a place in the
        // toolbar. Cards are grouped by band (in band order), each band is
        // packed into rows at the window's width, and the height budget is
        // shared so no band is starved: one row each when it fits, a short
        // 3-dot row otherwise, with the pinned bands' first rows preferred.
        std::vector<std::pair<int, std::vector<size_t>>> bands;
        for (size_t i = 0; i < cards.size(); ++i)
        {
            const int band = list[i].band;
            auto it = std::find_if (bands.begin(), bands.end(),
                [band] (const std::pair<int, std::vector<size_t>>& b)
                { return b.first == band; });
            if (it == bands.end())
            {
                bands.push_back ({ band, {} });
                it = bands.end() - 1;
            }
            it->second.push_back (i);
        }

        const int bottom = constraints.area.h > 0
                               ? constraints.area.getBottom() : 0;
        const int budget = bottom > 0 ? maxOf (0, bottom - constraints.area.y)
                                      : 1000000;

        struct Row
        {
            std::vector<size_t> cards;
            int h = 0;
        };

        const size_t bandCount = bands.size();
        std::vector<std::vector<Row>> bandRows (bandCount);
        for (size_t bi = 0; bi < bandCount; ++bi)
        {
            Row cur;
            int curW = 0;
            for (auto k : bands[bi].second)
            {
                if (! cur.cards.empty() && curW + gap + cards[k].w > areaW)
                {
                    bandRows[bi].push_back (cur);
                    cur = Row{};
                    curW = 0;
                }
                cur.cards.push_back (k);
                curW += (cur.cards.size() > 1 ? gap : 0) + cards[k].w;
                cur.h = maxOf (cur.h, cards[k].h);
            }
            if (! cur.cards.empty())
                bandRows[bi].push_back (cur);
        }

        // How many rows each band may place. `-1` is a 3-dot-only row,
        // `-2` is a band with no room at all (extreme windows).
        std::vector<int> allowed (bandCount, 0);
        std::vector<char> hasCards (bandCount, 0);
        int firstRows = 0;
        for (size_t bi = 0; bi < bandCount; ++bi)
            if (! bandRows[bi].empty())
            {
                hasCards[bi] = 1;
                firstRows += bandRows[bi][0].h + gap;
            }

        if (firstRows <= budget)
        {
            for (size_t bi = 0; bi < bandCount; ++bi)
                allowed[bi] = bandRows[bi].empty() ? 0 : 1;

            // Extra rows are shared round-robin (one more row per band at a
            // time), so the first band never swallows the whole budget: every
            // band hides some of its cards instead of only the last one.
            int remainingH = budget - firstRows;
            for (int r = 1; ; ++r)
            {
                bool added = false;
                for (size_t bi = 0; bi < bandCount; ++bi)
                    if ((int) bandRows[bi].size() > r
                        && remainingH >= bandRows[bi][(size_t) r].h + gap)
                    {
                        remainingH -= bandRows[bi][(size_t) r].h + gap;
                        allowed[bi] = r + 1;
                        added = true;
                    }
                if (! added) break;
            }
        }
        else
        {
            int chips = 0;
            for (size_t bi = 0; bi < bandCount; ++bi)
                if (hasCards[bi]) chips += chipH + gap;

            int placedChipH = 0;
            if (chips <= budget)
            {
                for (size_t bi = 0; bi < bandCount; ++bi)
                    if (hasCards[bi]) allowed[bi] = -1;

                int freeH = budget - chips;
                auto upgrade = [&] (size_t bi)
                {
                    if (! hasCards[bi] || allowed[bi] >= 1) return;
                    const int extra = maxOf (0, bandRows[bi][0].h - chipH);
                    if (freeH >= extra)
                    {
                        freeH -= extra;
                        allowed[bi] = 1;
                    }
                };

                for (int pinned : constraints.pinnedBands)
                    if (pinned >= 0 && pinned < (int) bandCount)
                        upgrade ((size_t) pinned);
                for (size_t bi = 0; bi < bandCount; ++bi)
                    upgrade (bi);

                for (size_t bi = 0; bi < bandCount; ++bi)
                {
                    // A band that kept only its 3-dot row has allowed -1;
                    // it has no row to extend.
                    if (allowed[bi] < 1) continue;

                    int r = allowed[bi];
                    while (r < (int) bandRows[bi].size()
                           && freeH >= bandRows[bi][(size_t) r].h + gap)
                    {
                        freeH -= bandRows[bi][(size_t) r].h + gap;
                        ++r;
                    }
                    allowed[bi] = r;
                }
            }
            else
            {
                for (size_t bi = 0; bi < bandCount; ++bi)
                    if (hasCards[bi])
                    {
                        if (placedChipH + chipH + gap <= budget)
                        {
                            allowed[bi] = -1;
                            placedChipH += chipH + gap;
                        }
                        else
                        {
                            allowed[bi] = -2;
                        }
                    }
            }
        }

        for (size_t bi = 0; bi < bandCount; ++bi)
        {
            if (! hasCards[bi]) continue;
            const int bandId = bands[bi].first;
            const int placedRows = allowed[bi];

            if (placedRows <= 0)
            {
                if (placedRows == -2)
                {
                    for (auto k : bands[bi].second)
                        out.hiddenCards.push_back (cards[k].index);
                    continue;
                }

                const int oy = y;
                out.bandOverflows.push_back ({ bandId,
                                               { constraints.area.x, oy,
                                                 ownW, chipH } });
                for (auto k : bands[bi].second)
                    out.hiddenCards.push_back (cards[k].index);
                y += chipH + gap;
                ++rows;
                continue;
            }

            int lastRowY = y;
            int lastRowEnd = constraints.area.x;
            int lastRowH = chipH;
            for (int r = 0; r < placedRows && r < (int) bandRows[bi].size(); ++r)
            {
                int x = constraints.area.x;
                const int rowY = y;
                for (auto k : bandRows[bi][(size_t) r].cards)
                {
                    CardPlacement placed;
                    placed.card = cards[k].index;
                    placed.bounds = { x, rowY, cards[k].w, cards[k].h };
                    placeCardCells (list[(size_t) placed.card], placed.bounds,
                                    constraints.scale, m, placed);
                    out.cards.push_back (std::move (placed));
                    x += cards[k].w + gap;
                    lastRowEnd = x - gap;
                }
                lastRowY = rowY;
                lastRowH = bandRows[bi][(size_t) r].h;
                y += bandRows[bi][(size_t) r].h + gap;
                ++rows;
            }

            for (size_t r = (size_t) placedRows; r < bandRows[bi].size(); ++r)
                for (auto k : bandRows[bi][r].cards)
                    out.hiddenCards.push_back (cards[k].index);

            if ((int) bandRows[bi].size() > placedRows)
            {
                // The band's own 3-dot sits at the end of its last visible
                // row; it is the band's access point, not a window edge.
                int ox = lastRowEnd + gap;
                int oy = lastRowY + maxOf (0, (lastRowH - chipH) / 2);
                if (ox + ownW > constraints.area.getRight())
                {
                    ox = constraints.area.x;
                    oy = y;
                    y = oy + chipH + gap;
                    ++rows;
                }
                out.bandOverflows.push_back ({ bandId, { ox, oy, ownW, chipH } });
            }
        }

        out.rows = rows;
        out.height = maxOf (0, y - gap - constraints.area.y);
        return out;
    }

    StripLayoutResult layoutStrip (const std::vector<CardSpecification>& list,
                                   const CardLayoutConstraints& constraints)
    {
        const auto& m = constraints.metrics;
        const int rh = scaled (m.stripRowH, constraints.scale);
        const int pad = atLeast (1, scaled (m.stripPad, constraints.scale));
        const int gap = atLeast (1, scaled (m.stripGroupGap, constraints.scale));
        const int right = constraints.area.getRight();
        int x = constraints.area.x, y = constraints.area.y;

        StripLayoutResult out;
        out.rowHeight = rh;

        for (size_t gi = 0; gi < list.size(); ++gi)
        {
            const auto& card = list[gi];
            int groupW = 0;
            for (const auto& it : card.items)
                groupW += it.flex ? it.minSliceDp : it.labelWidthDp + it.widthDp;
            const int gw = scaled (groupW, constraints.scale);

            // does the group fit on the current line?
            if (x > constraints.area.x && x + gw + gap > right)
            {
                x = constraints.area.x;
                y += rh;
            }
            int segX = x, segY = y;

            StripCardPlacement placed;
            placed.card = (int) gi;

            auto closeSegment = [&]
            {
                if (x > segX)
                    placed.segments.push_back ({ { segX, segY,
                                                   atLeast (1, x - segX), rh } });
            };

            for (size_t ii = 0; ii < card.items.size(); ++ii)
            {
                const auto& it = card.items[ii];
                CellPlacement p;
                p.item = (int) ii;
                p.hasLabel = it.hasLabel;
                p.hasComp = it.hasComp;

                if (it.flex)
                {
                    // the status line takes the rest of its line
                    const int minPx = scaled (it.minSliceDp, constraints.scale);
                    const int fw = maxOf (minPx, right - x - pad);
                    p.comp = { x + pad, y + pad,
                               atLeast (8, fw - 2 * pad), rh - 2 * pad };
                    placed.cells.push_back (p);
                    x += fw;
                    continue;
                }

                const int lw = scaled (it.labelWidthDp, constraints.scale);
                const int cw = scaled (it.widthDp, constraints.scale);
                if (x > constraints.area.x && x + lw + cw > right)
                {
                    closeSegment();
                    x = constraints.area.x;
                    y += rh;
                    segX = x;
                    segY = y;
                }
                p.label = { x + pad, y + pad,
                            atLeast (1, lw - 2 * pad), rh - 2 * pad };
                p.comp  = { x + lw + pad, y + pad,
                            atLeast (1, cw - 2 * pad), rh - 2 * pad };
                placed.cells.push_back (p);
                x += lw + cw;
            }
            closeSegment();
            x += gap;
            out.cards.push_back (std::move (placed));
        }

        out.rows = rh > 0 ? (y - constraints.area.y) / rh + 1 : 0;
        out.height = out.rows * rh;
        return out;
    }

    RowOverflowResult solveRowOverflow (int availableWidth,
                                        const std::vector<int>& widths,
                                        int gap, int overflowWidth)
    {
        RowOverflowResult out;
        out.overflowWidth = overflowWidth;

        int total = 0;
        for (size_t i = 0; i < widths.size(); ++i)
        {
            total += widths[i];
            if (i > 0) total += gap;
        }

        // Everything fits (or there is nothing to solve): no 3-dot, and the
        // caller's ordinary layout stays exactly as it was.
        if (widths.empty() || overflowWidth <= 0 || total <= availableWidth)
        {
            out.visible.reserve (widths.size());
            for (size_t i = 0; i < widths.size(); ++i)
                out.visible.push_back ((int) i);
            out.usedWidth = total;
            return out;
        }

        // Reserve the 3-dot first: the access point must always fit.
        int limit = availableWidth - overflowWidth - gap;
        if (limit < 0) limit = 0;

        int x = 0;
        for (size_t i = 0; i < widths.size(); ++i)
        {
            const int need = widths[i] + (out.visible.empty() ? 0 : gap);
            if (x + need <= limit)
            {
                out.visible.push_back ((int) i);
                x += need;
            }
            else
            {
                out.hidden.push_back ((int) i);
            }
        }

        out.overflowX = out.visible.empty() ? 0 : x + gap;
        out.usedWidth = out.overflowX + overflowWidth;
        return out;
    }
}
