/*
    UPICuitous - the bottom panel layout engine (refactoring wave R1.2).

    Expression-for-expression port of the bottom half of
    MainComponent::resized(). The JUCE rectangle helpers below repeat the
    juce::Rectangle semantics (including the clamping) so the extraction
    cannot move a pixel.
*/

#include "BottomLayoutEngine.h"
#include "UiMetrics.h"

#include <algorithm>
#include <cmath>

namespace upic::layout
{
    namespace
    {
        // The rectangle semantics live in LayoutRect.h, so this engine and
        // the overlay engine compute the same pixels with the same code.
        using rect::maxOf;
        using rect::minOf;
        using rect::clamp;
        using rect::reduced;
        using rect::removeFromTop;
        using rect::removeFromBottom;
        using rect::removeFromLeft;
        using rect::removeFromRight;

        int scaled (int dp, float scale) noexcept
        {
            return (int) std::lround ((float) dp * scale);
        }

        EditorColumnLayout layoutEditor (const Rect& column, float scale,
                                         const std::vector<int>& ideals,
                                         bool hasFocusButton)
        {
            EditorColumnLayout out;
            Rect col = column;

            // The bank-manager row is the panel's title row; the row below
            // it is the preset row.
            out.manager = reduced (removeFromTop (
                                       col, scaled (ui_metrics::panelTitle,
                                                    scale)), 2, 2);
            Rect t = removeFromTop (col, scaled (ui_metrics::controlRow, scale));

            // P1: Exit is never hidden. It takes the shared close-button
            // cell when the row has room, otherwise the compact fallback.
            if (hasFocusButton)
            {
                const int wide = scaled (ui_metrics::closeButton, scale);
                const int narrow = scaled (ui_metrics::compactCloseButton, scale);
                const int focusW = t.w >= wide ? wide : narrow;
                out.focusButton = reduced (removeFromRight (t, focusW), 1, 1);
                out.focusButtonIconOnly = focusW < wide;
            }

            int idealSum = 0;
            for (int ideal : ideals)
                idealSum += ideal;

            const int avail = t.w;
            for (size_t i = 0; i < ideals.size(); ++i)
            {
                const int rem = t.w;
                if (rem <= 0) break;
                const int w = clamp ((int) std::lround ((double) avail
                                            * (double) ideals[i]
                                            / (double) maxOf (1, idealSum)),
                                     1, rem);
                out.buttons.push_back (reduced (removeFromLeft (t, w), 1, 1));
            }

            out.editor = reduced (col, 2, 2);
            return out;
        }
    }

    EditorColumnLayout layoutEditorColumn (const Rect& column, float scale,
                                           const std::vector<int>& idealWidthsDp,
                                           bool hasFocusButton)
    {
        return layoutEditor (column, scale, idealWidthsDp, hasFocusButton);
    }

    TabStripLayout layoutTabStrip (const Rect& row, float scale)
    {
        TabStripLayout out;
        Rect tabs = row;

        out.osc = reduced (removeFromLeft (tabs, scaled (56, scale)), 1, 1);
        out.sample = reduced (removeFromLeft (tabs, scaled (76, scale)), 1, 1);
        out.live = reduced (removeFromLeft (tabs, scaled (56, scale)), 1, 1);

        if (tabs.w >= scaled (40, scale))
        {
            out.pm = reduced (removeFromLeft (tabs, scaled (40, scale)), 1, 1);
            out.pmVisible = true;
        }

        // P1: Exit is reserved before the optional view controls and is
        // never hidden. 64 dp is the normal cell; the 32 dp icon-only
        // fallback keeps it in a row that cannot fit the full label.
        {
            const int wide = scaled (ui_metrics::closeButton, scale);
            const int narrow = scaled (ui_metrics::compactCloseButton, scale);
            const int focusW = tabs.w >= wide ? wide : narrow;
            out.scoreFocus = reduced (removeFromRight (tabs, focusW), 1, 1);
            out.scoreFocusVisible = true;
            out.scoreFocusIconOnly = focusW < wide;
        }

        out.hints = reduced (removeFromRight (tabs, scaled (56, scale)), 1, 1);
        out.env = reduced (removeFromRight (tabs, scaled (46, scale)), 1, 1);
        out.wave = reduced (removeFromRight (tabs, scaled (52, scale)), 1, 1);

        if (tabs.w >= scaled (72, scale))
            out.workspace = reduced (removeFromRight (tabs, scaled (72, scale)), 1, 1);

        if (tabs.w >= scaled (52, scale))
        {
            out.arcList = reduced (removeFromRight (tabs, scaled (52, scale)), 1, 1);
            out.arcListVisible = true;
        }

        return out;
    }

    BottomLayoutResult layoutBottom (const BottomLayoutConstraints& constraints)
    {
        BottomLayoutResult out;

        const float s = constraints.scale;
        const bool anyEditors = constraints.waveEditor || constraints.envelopeEditor;
        const bool stripMode = constraints.landscape || ! anyEditors;

        const int minScoreH = 150, minEdH = 110, wantEdH = 300;
        const float wantEdHNow = (constraints.waveEditor && constraints.envelopeEditor)
                                   ? (float) wantEdH : 240.0f;
        int edH = anyEditors ? (int) std::lround (wantEdHNow * s) : 0;
        const int stripH = stripMode ? scaled (ui_metrics::voiceStrip, s) : 0;
        const int budget = constraints.area.h - scaled (minScoreH, s)
                                   - ui_metrics::rowGap - stripH;
        const int edCap = maxOf (scaled (minEdH, s),
                                 (int) std::lround ((float) maxOf (0, constraints.area.h
                                                                         - stripH)
                                                    * 0.42f));
        if (anyEditors)
            edH = minOf (edH, maxOf (scaled (minEdH, s), minOf (budget, edCap)));

        Rect area = constraints.area;
        Rect bottom = removeFromBottom (area, edH + stripH);
        if (anyEditors)
            out.viewBar = removeFromTop (bottom, scaled (ui_metrics::tabRow, s));
        else
            out.viewBar = removeFromBottom (area, scaled (ui_metrics::tabRow, s));

        if (stripMode)
            out.voiceStrip = removeFromBottom (bottom, stripH);
        else
            out.voiceColumn = removeFromRight (bottom,
                maxOf (scaled (150, s), bottom.w * 12 / 100));

        Rect waveCol, envCol;
        if (constraints.waveEditor && constraints.envelopeEditor)
        {
            if (bottom.w >= scaled (460, s))
            {
                waveCol = removeFromLeft (bottom, bottom.w * 42 / 100);
                envCol = bottom;
            }
            else
            {
                waveCol = removeFromTop (bottom, bottom.h / 2);
                envCol = bottom;
            }
        }
        else if (constraints.waveEditor)
        {
            waveCol = bottom;
        }
        else if (constraints.envelopeEditor)
        {
            envCol = bottom;
        }

        if (constraints.waveEditor)
            out.waveEditor = layoutEditor (waveCol, s,
                                           constraints.waveIdealsDp, true);
        if (constraints.envelopeEditor)
            out.envelopeEditor = layoutEditor (envCol, s,
                                               constraints.envelopeIdealsDp, true);

        if (stripMode)
        {
            Rect v = reduced (out.voiceStrip, 4, 4);
            out.voice.label = reduced (removeFromLeft (v, scaled (140, s)), 2, 2);
            const int bw = maxOf (1, v.w / 5);
            out.voice.assign = reduced (removeFromLeft (v, bw), 2, 2);
            out.voice.del    = reduced (removeFromLeft (v, bw), 2, 2);
            out.voice.mute   = reduced (removeFromLeft (v, bw), 2, 2);
            out.voice.dup    = reduced (removeFromLeft (v, bw), 2, 2);
            out.voice.selectAll = reduced (v, 2, 2);
        }
        else
        {
            Rect v = reduced (out.voiceColumn, 4, 4);
            out.voice.label = removeFromTop (v, scaled (20, s));

            Rect row = removeFromTop (v, scaled (ui_metrics::controlRow, s));
            out.voice.assign = reduced (removeFromLeft (row, row.w / 2), 2, 2);
            out.voice.del    = reduced (removeFromLeft (row, row.w / 2), 2, 2);
            out.voice.mute   = reduced (row, 2, 2);

            Rect row2 = removeFromTop (v, scaled (ui_metrics::controlRow, s));
            const int bw2 = maxOf (1, row2.w / 2);
            out.voice.dup = reduced (removeFromLeft (row2, bw2), 2, 2);
            out.voice.selectAll = reduced (row2, 2, 2);
        }

        removeFromBottom (area, ui_metrics::rowGap);
        out.tabStrip = layoutTabStrip (
            removeFromTop (area, scaled (ui_metrics::tabRow, s)), s);

        if (constraints.arcList)
        {
            const int panelW = minOf (scaled (300, s),
                                      maxOf (0, area.w - scaled (240, s)));
            if (panelW > 60)
            {
                out.arcList = reduced (removeFromRight (area, panelW), 2, 2);
                out.arcListVisible = true;
            }
        }

        out.canvas = area;
        if (constraints.workspace)
        {
            const int dividerX = out.canvas.x
                               + (int) std::lround ((double) out.canvas.w
                                                    * constraints.workspaceSplit)
                               - 3;
            out.splitter = { dividerX, out.canvas.y, 6, out.canvas.h };
            out.splitterVisible = true;
        }

        return out;
    }
}
