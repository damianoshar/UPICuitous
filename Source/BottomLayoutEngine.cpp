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
                                         bool hasFocusButton,
                                         bool snap = false, int overflowWidthDp = 34,
                                         int uniformButtonWidthDp = 0)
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
                const int wide = uniformButtonWidthDp > 0
                                     ? scaled (uniformButtonWidthDp, scale)
                                     : scaled (ui_metrics::closeButton, scale);
                const int narrow = uniformButtonWidthDp > 0
                                       ? wide
                                       : scaled (ui_metrics::compactCloseButton, scale);
                const int focusW = t.w >= wide ? wide : narrow;
                out.focusButton = reduced (removeFromRight (t, focusW), 1, 1);
                out.focusButtonIconOnly = focusW < wide;
            }

            const int avail = t.w;

            if (snap)
            {
                // Every preset keeps its default width; the row's own 3-dot
                // takes the buttons that do not fit. Nothing is squeezed.
                int total = 0;
                for (int ideal : ideals)
                    total += scaled (ideal, scale);

                const bool fits = total <= avail;
                const int overflowW = scaled (overflowWidthDp, scale);
                const int limit = fits ? avail : maxOf (0, avail - overflowW);

                int used = 0;
                for (size_t i = 0; i < ideals.size(); ++i)
                {
                    const int w = scaled (ideals[i], scale);
                    if (! fits && used + w > limit)
                    {
                        out.buttons.push_back ({});
                        out.hiddenButtons.push_back ((int) i);
                        continue;
                    }
                    out.buttons.push_back (reduced (removeFromLeft (t, w), 1, 1));
                    used += w;
                }

                if (! fits)
                {
                    out.hasOverflow = true;
                    out.overflow = reduced ({ t.x, t.y,
                                              maxOf (1, minOf (overflowW, t.w)),
                                              t.h }, 1, 1);
                }
                out.editor = reduced (col, 2, 2);
                return out;
            }

            int idealSum = 0;
            for (int ideal : ideals)
                idealSum += ideal;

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
                                           bool hasFocusButton,
                                           bool snap, int overflowWidthDp,
                                           int uniformButtonWidthDp)
    {
        return layoutEditor (column, scale, idealWidthsDp, hasFocusButton,
                             snap, overflowWidthDp, uniformButtonWidthDp);
    }

    VoiceArrangement voiceArrangementFor (int areaWidth, float scale)
    {
        // P5: the strip's budget is the label and the five buttons at
        // their minimum width. The window either has that room or it has
        // not - and the answer does not depend on the window's shape.
        const int stripNeed = ui_metrics::voiceStripWidth (scale);

        if (areaWidth >= stripNeed)
            return VoiceArrangement::strip;

        // The strip stays a bottom row and wraps onto two rows rather than
        // taking a column beside the editors.
        return VoiceArrangement::wrappedStrip;
    }

    TabStripLayout layoutTabStrip (const Rect& row, float scale,
                                   const TabStripWidths& widths, bool snap)
    {
        TabStripLayout out;
        Rect tabs = row;

        const int oscW  = scaled (widths.osc, scale);
        const int samW  = scaled (widths.sample, scale);
        const int liveW = scaled (widths.live, scale);
        const int pmW   = scaled (widths.pm, scale);
        const int bankW = scaled (widths.bank, scale);
        const int hintsW = scaled (widths.hints, scale);
        const int envW  = scaled (widths.env, scale);
        const int waveW = scaled (widths.wave, scale);
        const int wsW   = scaled (widths.workspace, scale);
        const int arcW  = scaled (widths.arcList, scale);
        const int exitWide  = scaled (widths.close, scale);
        const int exitNarrow = scaled (widths.closeIcon, scale);
        const int overflowW = scaled (widths.overflow, scale);

        // --- the priority (P5's order) --------------------------------------
        // The focus button is never hidden. Then the material tabs, then the
        // view toggles, then the workspace and the arc list: the lowest
        // priority goes first when the row is too narrow.
        bool showOsc = true, showSample = true, showLive = true, showPm = true;
        bool showBank = true;
        bool showHints = true, showEnv = true, showWave = true;
        bool showWs = true, showArc = true;
        int exitW = exitWide;

        auto total = [&] () -> int
        {
            int t = exitW;
            if (showOsc)    t += oscW;
            if (showSample) t += samW;
            if (showLive)   t += liveW;
            if (showPm)     t += pmW;
            if (showBank)   t += bankW;
            if (showHints)  t += hintsW;
            if (showEnv)    t += envW;
            if (showWave)   t += waveW;
            if (showWs)     t += wsW;
            if (showArc)    t += arcW;
            return t;
        };

        struct Drop { bool* flag; };
        // U9h: the bank yields before PM, which is the order the strip already
        // keeps for a material added late - PM gave way to Live, Sample and Osc,
        // and the bank gives way to PM as well. A tab the strip drops is not lost:
        // in snap mode it goes behind the strip's own 3-dot, and selecting an arc
        // of that material lights its tab and sets the layer without the button.
        const Drop drops[] =
        {
            { &showArc }, { &showWs }, { &showWave }, { &showEnv },
            { &showHints }, { &showBank }, { &showPm }
        };

        if (snap)
        {
            // Snap mode: every cell keeps its measured width. When the row
            // cannot hold them all, the strip's own 3-dot takes its cell and
            // the low priority cells go behind it instead of being hidden
            // without a way back.
            if (total() > tabs.w)
            {
                auto totalWithDot = [&] () -> int { return total() + overflowW; };
                for (const auto& d : drops)
                {
                    if (totalWithDot() <= tabs.w) break;
                    *d.flag = false;
                }
                if (totalWithDot() > tabs.w && exitW > exitNarrow)
                {
                    exitW = exitNarrow;
                    for (const auto& d : drops)
                    {
                        if (totalWithDot() <= tabs.w) break;
                        *d.flag = false;
                    }
                }
                while (totalWithDot() > tabs.w)
                {
                    if (showLive)        showLive = false;
                    else if (showSample) showSample = false;
                    else if (showOsc)    showOsc = false;
                    else break;
                }
                // The 3-dot is shown when it has room beside the focus cell.
                out.overflowVisible = tabs.w >= exitW + overflowW;
            }
        }
        else
        {
        for (const auto& d : drops)
        {
            if (total() <= tabs.w) break;
            *d.flag = false;
        }

        // P1: the focus button keeps its caption when the row can hold it.
        // When even it and the material tabs do not fit, it falls back to
        // the icon-only cell - it is never hidden.
        if (total() > tabs.w && exitW > exitNarrow)
        {
            exitW = exitNarrow;
            for (const auto& d : drops)
            {
                if (total() <= tabs.w) break;
                *d.flag = false;
            }
        }

        // The material tabs are the content's own switcher: they are the
        // last to go, and they go from the end.
        while (total() > tabs.w)
        {
            if (showLive)        showLive = false;
            else if (showSample) showSample = false;
            else if (showOsc)    showOsc = false;
            else break;
        }
        }

        if (showOsc)
        {
            out.osc = reduced (removeFromLeft (tabs, oscW), 1, 1);
            out.oscVisible = true;
        }
        else out.oscVisible = false;
        if (showSample)
        {
            out.sample = reduced (removeFromLeft (tabs, samW), 1, 1);
            out.sampleVisible = true;
        }
        else out.sampleVisible = false;
        if (showLive)
        {
            out.live = reduced (removeFromLeft (tabs, liveW), 1, 1);
            out.liveVisible = true;
        }
        else out.liveVisible = false;
        if (showPm && tabs.w >= pmW)
        {
            out.pm = reduced (removeFromLeft (tabs, pmW), 1, 1);
            out.pmVisible = true;
        }
        // U9h: the bank follows PM's cell and only when PM got one. A strip that
        // showed Osc | Sample | Live | Bank would say the bank is the fourth
        // material, which is the confusion the mode gap at 4 already forbids.
        if (showBank && out.pmVisible && tabs.w >= bankW)
        {
            out.bank = reduced (removeFromLeft (tabs, bankW), 1, 1);
            out.bankVisible = true;
        }

        // the focus button sits at the right end of the row.
        out.scoreFocus = reduced (removeFromRight (tabs, minOf (exitW, tabs.w)), 1, 1);
        out.scoreFocusVisible = true;
        out.scoreFocusIconOnly = exitW < exitWide;

        if (showHints)
        {
            out.hints = reduced (removeFromRight (tabs, hintsW), 1, 1);
            out.hintsVisible = true;
        }
        else out.hintsVisible = false;
        if (showEnv)
        {
            out.env = reduced (removeFromRight (tabs, envW), 1, 1);
            out.envVisible = true;
        }
        else out.envVisible = false;
        if (showWave)
        {
            out.wave = reduced (removeFromRight (tabs, waveW), 1, 1);
            out.waveVisible = true;
        }
        else out.waveVisible = false;
        if (showWs)
        {
            out.workspace = reduced (removeFromRight (tabs, wsW), 1, 1);
            out.workspaceVisible = true;
        }
        else out.workspaceVisible = false;
        if (showArc)
        {
            out.arcList = reduced (removeFromRight (tabs, arcW), 1, 1);
            out.arcListVisible = true;
        }
        else out.arcListVisible = false;

        // Snap mode: the 3-dot sits to the left of the view toggles it
        // stands in for. When it has no room beside the focus cell it is
        // not shown.
        if (snap && out.overflowVisible)
        {
            if (tabs.w >= overflowW)
                out.overflow = reduced (removeFromRight (tabs, overflowW), 1, 1);
            else
                out.overflowVisible = false;
        }

        return out;
    }

    BottomLayoutResult layoutBottom (const BottomLayoutConstraints& constraints)
    {
        BottomLayoutResult out;

        namespace resp = ui_metrics::responsive;

        const float s = constraints.scale;
        const bool anyEditors = constraints.waveEditor || constraints.envelopeEditor;

        // P5: the voice controls' arrangement comes from the measured
        // budget - the label and the five buttons at their minimum width -
        // and not from the window's width against its height. A square
        // window therefore gets the same answer on either side of the
        // diagonal. The controls always stay a bottom row; a row that is
        // too narrow for one strip row wraps onto two.
        const auto arrangement = voiceArrangementFor (constraints.area.w, s);
        out.voiceArrangement = arrangement;
        const bool wrapped = arrangement == VoiceArrangement::wrappedStrip;

        // P5: one editor wants the same height as two - the score's minimum
        // decides whether it can have it - and the 42% cap stays a maximum
        // rather than a target.
        const int minScoreH = resp::scoreMinHeight;
        const int minEdH = resp::editorMinHeight;
        int edH = anyEditors ? scaled (resp::editorWantHeight, s) : 0;
        const int stripH = scaled (ui_metrics::voiceStrip, s) * (wrapped ? 2 : 1);
        const int budget = constraints.area.h - scaled (minScoreH, s)
                                   - ui_metrics::rowGap - stripH;
        const int edCap = maxOf (scaled (minEdH, s),
                                 (int) std::lround ((float) maxOf (0, constraints.area.h
                                                                         - stripH)
                                                    * (float) resp::editorHeightCapPercent
                                                    / 100.0f));
        if (anyEditors)
            edH = minOf (edH, maxOf (scaled (minEdH, s), minOf (budget, edCap)));

        Rect area = constraints.area;
        Rect bottom = removeFromBottom (area, edH + stripH);
        if (anyEditors)
            out.viewBar = removeFromTop (bottom, scaled (ui_metrics::tabRow, s));
        else
            out.viewBar = removeFromBottom (area, scaled (ui_metrics::tabRow, s));

        out.voiceStrip = removeFromBottom (bottom, stripH);

        Rect waveCol, envCol;
        if (constraints.waveEditor && constraints.envelopeEditor)
        {
            // The two editors always sit side by side in one row: the wave
            // editor takes its share of the row, clamped to its own minimum
            // and to the room the envelope editor needs for itself. When
            // the row is narrower than two minimum columns, they split the
            // row in half instead of stacking.
            const int minCol = scaled (resp::editorMinWidth, s);
            const int gap = scaled (resp::editorGap, s);
            const int share = bottom.w * resp::waveSharePercent / 100;
            const int cap = bottom.w * resp::waveMaxSharePercent / 100;
            int waveW = clamp (share, minCol,
                               minOf (cap, bottom.w - minCol));
            if (bottom.w < minCol * 2 + gap)
                waveW = maxOf (1, bottom.w / 2);
            waveCol = removeFromLeft (bottom, waveW);
            envCol = bottom;
            out.editorsSideBySide = true;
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
                                           constraints.waveIdealsDp, true,
                                           constraints.snap,
                                           constraints.presetOverflowWidthDp,
                                           constraints.waveUniformWidthDp);
        if (constraints.envelopeEditor)
            out.envelopeEditor = layoutEditor (envCol, s,
                                               constraints.envelopeIdealsDp, true,
                                               constraints.snap,
                                               constraints.presetOverflowWidthDp,
                                               constraints.envelopeUniformWidthDp);

        {
            Rect v = reduced (out.voiceStrip, resp::voiceStripPad,
                                          resp::voiceStripPad);
            if (wrapped)
            {
                // P5: the row is too narrow for five buttons at their
                // minimum, so it wraps: the label and three buttons on the
                // first row, the last two on the second. The two rows
                // share the strip's height evenly.
                Rect row1 = removeFromTop (v, v.h / 2);
                Rect row2 = v;
                out.voice.label = reduced (removeFromLeft (
                    row1, scaled (resp::voiceLabelWidth, s)),
                    resp::voiceButtonMargin, resp::voiceButtonMargin);
                const int bw1 = maxOf (1, row1.w / 3);
                out.voice.assign = reduced (removeFromLeft (row1, bw1),
                    resp::voiceButtonMargin, resp::voiceButtonMargin);
                out.voice.del    = reduced (removeFromLeft (row1, bw1),
                    resp::voiceButtonMargin, resp::voiceButtonMargin);
                out.voice.mute   = reduced (removeFromLeft (row1, bw1),
                    resp::voiceButtonMargin, resp::voiceButtonMargin);
                const int bw2 = maxOf (1, row2.w / 2);
                out.voice.dup = reduced (removeFromLeft (row2, bw2),
                    resp::voiceButtonMargin, resp::voiceButtonMargin);
                out.voice.selectAll = reduced (row2,
                    resp::voiceButtonMargin, resp::voiceButtonMargin);
            }
            else
            {
                out.voice.label = reduced (removeFromLeft (
                    v, scaled (resp::voiceLabelWidth, s)),
                    resp::voiceButtonMargin, resp::voiceButtonMargin);
                const int bw = maxOf (1, v.w / 5);
                out.voice.assign = reduced (removeFromLeft (v, bw),
                    resp::voiceButtonMargin, resp::voiceButtonMargin);
                out.voice.del    = reduced (removeFromLeft (v, bw),
                    resp::voiceButtonMargin, resp::voiceButtonMargin);
                out.voice.mute   = reduced (removeFromLeft (v, bw),
                    resp::voiceButtonMargin, resp::voiceButtonMargin);
                out.voice.dup    = reduced (removeFromLeft (v, bw),
                    resp::voiceButtonMargin, resp::voiceButtonMargin);
                out.voice.selectAll = reduced (v,
                    resp::voiceButtonMargin, resp::voiceButtonMargin);
            }
        }

        removeFromBottom (area, ui_metrics::rowGap);
        out.tabStrip = layoutTabStrip (
            removeFromTop (area, scaled (ui_metrics::tabRow, s)), s,
            constraints.tabWidths, constraints.snap);

        // P5: the panel takes its own width, and the canvas keeps its
        // minimum beside it. Below the panel's minimum the panel is not
        // shown at all - the toggle follows the panel. Whether it fits is
        // a property of the canvas, so it is answered either way.
        {
            const int panelW = minOf (scaled (resp::arcListMaxWidth, s),
                                      maxOf (0, area.w
                                               - scaled (resp::arcListCanvasMin, s)));
            out.arcListFits = panelW >= scaled (resp::arcListMinWidth, s);
            if (constraints.arcList && out.arcListFits)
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
